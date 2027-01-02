#include "Backup.h"
#include "Language.h"

namespace
{
constexpr const char* const files[] { "settings.xml", "audio.xml", "midi.xml", "practice.xml", "session.pedalo", "setlists.xml", "jamtracks.xml" };
constexpr const char* const marker = "pedalo-backup.txt";
constexpr juce::int64 largestFile = 64 * 1024 * 1024; // presets hold the state of plug-ins, which can be big
constexpr int mostFiles = 20000;

juce::File pendingFolder (const juce::File& root) { return root.getChildFile ("Restore"); }
}

bool backup::belongs (const juce::String& path)
{
    for (auto* f : files)
        if (path == f)
            return true;
    if (! path.startsWith ("Presets/") || ! path.endsWith (".pedalo") || path.containsAnyOf ("\\:*?\"<>|"))
        return false;
    for (auto& part : juce::StringArray::fromTokens (path, "/", {}))
        if (part.isEmpty() || part.startsWithChar ('.') || part.endsWithChar ('.') || part.endsWithChar (' '))
            return false;
    return true;
}

juce::String backup::create (const juce::File& root, const juce::File& zip)
{
    juce::ZipFile::Builder builder;
    const juce::String note ("Pedalo backup 1\n");
    builder.addEntry (new juce::MemoryInputStream (note.toRawUTF8(), note.getNumBytesAsUTF8(), true), 9, marker, juce::Time::getCurrentTime());
    for (auto* f : files)
        if (const auto file = root.getChildFile (f); file.existsAsFile())
            builder.addFile (file, 9, f);
    for (const auto& f : root.getChildFile ("Presets").findChildFiles (juce::File::findFiles, true, "*.pedalo"))
        if (const auto path = f.getRelativePathFrom (root).replaceCharacter ('\\', '/'); belongs (path))
            builder.addFile (f, 9, path);

    const juce::TemporaryFile temp (zip);
    auto written = false;
    {
        juce::FileOutputStream out (temp.getFile());
        written = out.openedOk() && builder.writeToStream (out, nullptr);
        out.flush();
        written = written && out.getStatus().wasOk();
    }
    return written && temp.overwriteTargetFileWithTemporary() ? juce::String()
                                                              : tr (u8"백업 파일을 쓸 수 없습니다. 디스크 공간과 권한을 확인해 주세요.", u8"Couldn't write the backup. Please check the free disk space and permissions.");
}

juce::String backup::prepareRestore (const juce::File& file, const juce::File& root)
{
    const auto notOurs = tr (u8"Pedalo 백업 파일이 아니거나 손상되었습니다.", u8"This isn't a Pedalo backup, or it is damaged.");
    juce::ZipFile zip (file);
    if (zip.getIndexOfFileName (marker) < 0 || zip.getNumEntries() > mostFiles)
        return notOurs;
    const auto folder = pendingFolder (root);
    const auto fail = [&folder] (const juce::String& why) { folder.deleteRecursively(); return why; };
    folder.deleteRecursively();
    for (int i = 0; i < zip.getNumEntries(); ++i)
    {
        const auto* entry = zip.getEntry (i);
        if (entry->filename == marker)
            continue;
        if (! belongs (entry->filename) || entry->isSymbolicLink || entry->uncompressedSize > largestFile)
            return fail (notOurs);
        const std::unique_ptr<juce::InputStream> in (zip.createStreamForEntry (i));
        juce::MemoryBlock data;
        if (in == nullptr || (juce::int64) in->readIntoMemoryBlock (data, (size_t) entry->uncompressedSize) != entry->uncompressedSize || juce::parseXML (data.toString()) == nullptr)
            return fail (notOurs);
        const auto target = folder.getChildFile (entry->filename);
        if (! target.getParentDirectory().createDirectory() || ! target.replaceWithData (data.getData(), data.getSize()))
            return fail (tr (u8"파일을 쓸 수 없습니다. 디스크 공간과 권한을 확인해 주세요.", u8"Couldn't write the file. Please check the free disk space and permissions."));
    }
    // Only a complete one has this
    return folder.createDirectory() && folder.getChildFile (marker).create() ? juce::String() : fail (notOurs);
}

void backup::cancelRestore (const juce::File& root) { pendingFolder (root).deleteRecursively(); }

bool backup::applyPending (const juce::File& root)
{
    const auto folder = pendingFolder (root);
    if (! folder.getChildFile (marker).existsAsFile())
    {
        folder.deleteRecursively();
        return false;
    }
    const auto safety = root.getChildFile ("Backups").getNonexistentChildFile (juce::Time::getCurrentTime().formatted ("before-restore-%Y%m%d-%H%M%S"), ".zip");
    if (! safety.getParentDirectory().createDirectory() || create (root, safety).isNotEmpty())
        return false; // not without a way back; tried again at the next start
    for (const auto& f : folder.findChildFiles (juce::File::findFiles, true))
        if (f.getFileName() != marker)
        {
            const auto target = root.getChildFile (f.getRelativePathFrom (folder));
            target.getParentDirectory().createDirectory();
            f.copyFileTo (target);
        }
    folder.deleteRecursively();
    return true;
}
