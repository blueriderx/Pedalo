#include "SongBook.h"
#include <cmath>

static juce::StringArray pathsOf (const juce::Array<juce::File>& files)
{
    juce::StringArray paths;
    for (auto& f : files)
        paths.add (f.getFullPathName());
    return paths;
}

SongBook::SongBook (juce::File f) : file (std::move (f))
{
    const auto xml = juce::parseXML (file);
    if (xml == nullptr || ! xml->hasTagName ("SONGS"))
        return;
    for (auto* s : xml->getChildWithTagNameIterator ("SONG"))
    {
        Entry e;
        for (auto* c : s->getChildIterator())
        {
            const Part p { c->getStringAttribute ("name").substring (0, 60), c->getDoubleAttribute ("from"), c->getDoubleAttribute ("to") };
            if (const auto path = c->getStringAttribute ("path"); c->hasTagName ("FILE") && juce::File::isAbsolutePath (path))
                e.files.add (path);
            else if (c->hasTagName ("PART") && std::isfinite (p.from) && std::isfinite (p.to) && p.from >= 0 && p.to > p.from && (int) e.parts.size() < mostParts)
                e.parts.push_back (p);
        }
        if (! e.files.isEmpty() && (int) entries.size() < mostSongs)
            entries.push_back (std::move (e));
    }
}

void SongBook::save() const
{
    if (file == juce::File())
        return;
    juce::XmlElement xml ("SONGS");
    for (auto& e : entries)
    {
        auto* s = xml.createNewChildElement ("SONG");
        for (auto& f : e.files)
            s->createNewChildElement ("FILE")->setAttribute ("path", f);
        for (auto& p : e.parts)
        {
            auto* x = s->createNewChildElement ("PART");
            x->setAttribute ("name", p.name);
            x->setAttribute ("from", p.from);
            x->setAttribute ("to", p.to);
        }
    }
    xml.writeTo (file);
}

SongBook::Entry* SongBook::findEntry (const juce::Array<juce::File>& files)
{
    const auto paths = pathsOf (files);
    for (auto& e : entries)
        if (e.files == paths)
            return &e;
    return nullptr;
}
const SongBook::Entry* SongBook::find (const juce::Array<juce::File>& files) const { return const_cast<SongBook*> (this)->findEntry (files); }

void SongBook::opened (const juce::Array<juce::File>& files)
{
    if (files.isEmpty())
        return;
    Entry e { pathsOf (files), {} };
    if (auto* old = findEntry (files))
    {
        e = *old;
        entries.erase (entries.begin() + (old - entries.data()));
    }
    entries.insert (entries.begin(), std::move (e));
    if ((int) entries.size() > mostSongs)
        entries.resize ((size_t) mostSongs);
    save();
}

void SongBook::addPart (const juce::Array<juce::File>& files, Part p)
{
    if (auto* e = findEntry (files); e != nullptr && (int) e->parts.size() < mostParts && p.to > p.from)
    {
        e->parts.push_back (std::move (p));
        std::sort (e->parts.begin(), e->parts.end(), [] (auto& a, auto& b) { return a.from < b.from; });
        save();
    }
}

void SongBook::removePart (const juce::Array<juce::File>& files, int i)
{
    if (auto* e = findEntry (files); e != nullptr && juce::isPositiveAndBelow (i, (int) e->parts.size()))
    {
        e->parts.erase (e->parts.begin() + i);
        save();
    }
}
