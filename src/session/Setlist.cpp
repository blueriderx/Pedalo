#include "Setlist.h"

bool Setlists::load (const juce::File& f)
{
    const auto xml = juce::parseXML (f);
    if (xml == nullptr || ! xml->hasTagName ("SETLISTS"))
        return false;
    lists.clear();
    for (auto* l : xml->getChildWithTagNameIterator ("LIST"))
    {
        Setlist list { l->getStringAttribute ("name"), {} };
        for (auto* s : l->getChildWithTagNameIterator ("SONG"))
            list.songs.push_back ({ s->getStringAttribute ("title"), s->getStringAttribute ("preset"), juce::jlimit (-1, 3, s->getIntAttribute ("scene", -1)) });
        lists.push_back (std::move (list));
    }
    active = juce::jlimit (-1, (int) lists.size() - 1, xml->getIntAttribute ("active", -1));
    position = -1;
    return true;
}

bool Setlists::save (const juce::File& f) const
{
    juce::XmlElement xml ("SETLISTS");
    xml.setAttribute ("active", active);
    for (auto& l : lists)
    {
        auto* e = xml.createNewChildElement ("LIST");
        e->setAttribute ("name", l.name);
        for (auto& s : l.songs)
        {
            auto* x = e->createNewChildElement ("SONG");
            x->setAttribute ("title", s.title);
            x->setAttribute ("preset", s.preset);
            if (s.scene >= 0)
                x->setAttribute ("scene", s.scene);
        }
    }
    return xml.writeTo (f); // via a temporary file
}
