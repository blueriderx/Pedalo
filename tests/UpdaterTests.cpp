// Updating: which answers from GitHub count, and that only an intact installer is ever started. No network, except updateCommand().
#include "Harness.h"
#include "Platform.h"
#include "session/Updater.h"
#include <juce_cryptography/juce_cryptography.h>

namespace
{
// shortcut: copies of the helpers in Tests.cpp, which are static there.
bool pumpUntil (std::function<bool()> done, int timeoutMs)
{
    const auto end = juce::Time::getMillisecondCounter() + (juce::uint32) timeoutMs;
    while (! done())
    {
        dispatchPendingMessages();
        if (juce::Time::getMillisecondCounter() > end)
            return false;
        juce::Thread::sleep (2);
    }
    return true;
}
struct TempFolder
{
    TempFolder() { folder.createDirectory(); }
    ~TempFolder() { folder.deleteRecursively(); }
    juce::File folder = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile (juce::String (u8"Pedalo 테스트 ") + juce::Uuid().toString());
};
juce::String answer (const juce::String& version, juce::int64 size, const juce::String& sha, const juce::String& extra = {})
{
    const auto name = "Pedalo-" + version + "-Setup.exe";
    return "{\"tag_name\":\"v" + version + "\"," + extra + "\"assets\":[{\"name\":\"Pedalo-" + version + ".dmg\",\"size\":5},{\"name\":\"" + name + "\",\"size\":" + juce::String (size)
           + ",\"digest\":\"sha256:" + sha + "\",\"browser_download_url\":\"https://github.com/blueriderx/Pedalo/releases/download/v" + version + "/" + name + "\"}]}";
}
}

void testUpdater()
{
    check (Updater::isNewer ("0.3.10", "0.3.9") && Updater::isNewer ("1.0.0", "0.99.99") && ! Updater::isNewer ("0.3.2", "0.3.2") && ! Updater::isNewer ("0.3.1", "0.3.2"), "Versions compare by number");
    check (! Updater::isNewer ("9.9", "0.3.2") && ! Updater::isNewer ("9.9.9-beta", "0.3.2") && ! Updater::isNewer ("9.9.9/../x", "0.3.2") && ! Updater::isNewer ("", "0.3.2"), "... and anything else is no version");

    const auto sha = juce::String::repeatedString ("ab", 32);
    const auto good = answer ("9.8.7", 1000, sha);
    bool valid = false;
    const auto r = Updater::parse (good, "0.3.2", valid);
    check (valid && r && r->version == "9.8.7" && r->size == 1000 && r->sha256 == sha && r->page().endsWith ("/Pedalo/releases/tag/v9.8.7"), "A newer release with its installer is found");
    check (! Updater::parse (good, "9.8.7", valid) && valid, "... and the same version is up to date");
    for (const auto& [what, json] : { std::pair<const char*, juce::String> { "a draft", answer ("9.8.7", 1000, sha, "\"draft\":true,") },
                                      { "a prerelease", answer ("9.8.7", 1000, sha, "\"prerelease\":true,") },
                                      { "another address", good.replace ("github.com/blueriderx", "github.com/someone") },
                                      { "no https", good.replace ("https:", "http:") },
                                      { "no hash", good.replace ("sha256:", "md5:") },
                                      { "a short hash", answer ("9.8.7", 1000, "abab") },
                                      { "no size", answer ("9.8.7", 0, sha) },
                                      { "an absurd size", answer ("9.8.7", 5000000000, sha) },
                                      { "no installer for Windows", good.replace ("-Setup.exe\",\"size", "-Other.exe\",\"size") } })
        check (! Updater::parse (json, "0.3.2", valid) && valid, juce::String ("Not offered: ") + what);
    for (auto* json : { "", "<html>", "[]", "{}", "{\"tag_name\":\"v../../x\"}", "{\"tag_name\":7}" })
        check (! Updater::parse (json, "0.3.2", valid) && ! valid, juce::String ("Not an answer: ") + json);

    TempFolder t;
    const auto folder = t.folder.getChildFile ("Updates");
    folder.createDirectory();
    folder.getChildFile ("old.exe").replaceWithText ("x");
    juce::MemoryBlock file (300000);
    for (size_t i = 0; i < file.getSize(); ++i)
        file[i] = (char) (i * 7 + i / 251);
    auto served = file;
    auto json = answer ("9.8.7", (juce::int64) file.getSize(), juce::SHA256 (file).toHexString());
    int status = 200, launches = 0;
    bool starts = true;
    juce::String arguments;
    juce::File started;
    Updater u (folder, "0.3.2");
    check (! folder.exists(), "Old installers are cleared away at the start");
    u.open = [&] (const juce::String& url, int& s) -> std::unique_ptr<juce::InputStream>
    {
        s = status;
        if (status == 0)
            return nullptr;
        if (url == Updater::latestUrl)
            return std::make_unique<juce::MemoryInputStream> (json.toRawUTF8(), json.getNumBytesAsUTF8(), true);
        return std::make_unique<juce::MemoryInputStream> (served, true);
    };
    u.launch = [&] (const juce::File& f, const juce::String& a) { ++launches; started = f; arguments = a; return starts; };
    const auto settle = [&] { return pumpUntil ([&] { return u.state() == Updater::State::idle || u.state() == Updater::State::ready; }, 10000); };
    const auto installers = [&] { return folder.getNumberOfChildFiles (juce::File::findFiles); };

    status = 0;
    u.check();
    check (settle() && u.error().isNotEmpty() && ! u.hasChecked() && ! u.available(), "Offline: an error, and nothing on offer");
    status = 403;
    u.check();
    check (settle() && u.error().contains ("403") && ! u.available(), "Refused by GitHub: likewise, with the status");
    status = 200;
    u.download();
    check (u.state() == Updater::State::idle && ! u.install() && launches == 0, "Nothing to download or install before a release is found");
    u.check();
    check (settle() && u.error().isEmpty() && u.hasChecked() && u.available() && u.available()->version == "9.8.7", "A check finds the release");

    served[1234] = (char) (served[1234] + 1);
    u.download();
    check (settle() && u.state() == Updater::State::idle && u.error().isNotEmpty() && installers() == 0 && ! u.install() && launches == 0, "One changed byte: refused and deleted");
    served = file;
    served.setSize (file.getSize() - 1);
    u.download();
    check (settle() && u.state() == Updater::State::idle && u.error().isNotEmpty() && installers() == 0, "Cut short: refused");
    served = file;
    served.append ("x", 1);
    u.download();
    check (settle() && u.state() == Updater::State::idle && u.error().isNotEmpty() && installers() == 0, "Too long: refused");
    served = file;
    u.download();
    u.cancel();
    check (settle() && u.error().isEmpty() && (u.state() == Updater::State::ready || installers() == 0), "Cancelling is no error and leaves nothing behind");
    if (u.state() == Updater::State::idle)
        u.download();
    check (settle() && u.state() == Updater::State::ready && u.error().isEmpty() && juce::exactlyEqual (u.progress(), 1.0f), "An intact installer is ready");

    const auto installer = folder.getChildFile ("Pedalo-9.8.7-Setup.exe");
    installer.replaceWithText ("swapped");
    check (! u.install() && launches == 0 && u.state() == Updater::State::idle && ! installer.exists() && u.error().isNotEmpty(), "Swapped after the download: not started, and deleted");
    u.download();
    settle();
    starts = false;
    check (! u.install() && launches == 1 && u.state() == Updater::State::idle && u.error().isNotEmpty(), "An installer that doesn't start is reported");
    starts = true;
    u.download();
    settle();
    check (u.install() && launches == 2 && started == installer && arguments.contains ("/SILENT") && arguments.contains ("/relaunch=1"), "The installer starts quietly and is told to open the app again");
    check (! Updater::isInstalledCopy(), "A build of our own is no installed copy");
}

int updateCommand (const juce::String& pretendedVersion)
{
    TempFolder t;
    Updater u (t.folder.getChildFile ("Updates"), pretendedVersion);
    int launches = 0;
    u.launch = [&] (const juce::File& f, const juce::String& a) { ++launches; std::cout << "would start " << f.getFileName() << " " << a << std::endl; return true; };
    u.check();
    pumpUntil ([&] { return u.state() == Updater::State::idle; }, 30000);
    std::cout << "check: " << (u.error().isEmpty() ? "ok" : u.error()) << ", " << (u.available() ? u.available()->version + " " + u.available()->sha256 : juce::String ("up to date")) << std::endl;
    if (! u.available())
        return u.error().isEmpty() ? 0 : 1;
    u.download();
    pumpUntil ([&] { return u.state() != Updater::State::downloading; }, 120000);
    std::cout << "download: " << (u.error().isEmpty() ? "ok" : u.error()) << std::endl;
    return u.install() && launches == 1 ? 0 : 1;
}
