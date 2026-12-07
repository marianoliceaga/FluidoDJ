#include "streaming/OfflineLocker.h"

namespace bati
{

namespace
{
    constexpr juce::int64 dayMs = 24LL * 60 * 60 * 1000;
}

OfflineLocker::OfflineLocker (juce::File f)
    : folder (std::move (f))
{
    load();
}

//== Index =======================================================================
juce::var OfflineLocker::toVar (const StreamingTrack& t)
{
    auto* o = new juce::DynamicObject();
    o->setProperty ("provider", t.provider);
    o->setProperty ("id", t.id);
    o->setProperty ("artist", t.artist);
    o->setProperty ("title", t.title);
    o->setProperty ("genre", t.genre);
    o->setProperty ("duration", t.duration);
    o->setProperty ("bpm", t.bpm);
    o->setProperty ("key", t.key.isValid() ? t.key.toCamelot() : juce::String());
    o->setProperty ("artwork", t.artworkUrl);
    o->setProperty ("page", t.pageUrl);
    o->setProperty ("ext", t.fileExtension);
    return juce::var (o);
}

StreamingTrack OfflineLocker::fromVar (const juce::var& v)
{
    StreamingTrack t;
    t.provider      = v["provider"].toString();
    t.id            = v["id"].toString();
    t.artist        = v["artist"].toString();
    t.title         = v["title"].toString();
    t.genre         = v["genre"].toString();
    t.duration      = (double) v["duration"];
    t.bpm           = (double) v["bpm"];
    t.key           = MusicalKey::parse (v["key"].toString());
    t.artworkUrl    = v["artwork"].toString();
    t.pageUrl       = v["page"].toString();
    t.fileExtension = v["ext"].toString().isNotEmpty() ? v["ext"].toString() : juce::String ("mp3");
    return t;
}

void OfflineLocker::load()
{
    entries.clear();
    verified.clear();

    const auto json = juce::JSON::parse (indexFile());

    if (auto* tracks = json["tracks"].getArray())
    {
        for (const auto& v : *tracks)
        {
            Entry e;
            e.track    = fromVar (v);
            e.fileName = v["file"].toString();
            e.added    = (juce::int64) v["added"];

            // Skip broken entries and files deleted by hand.
            if (e.track.id.isNotEmpty() && e.fileName.isNotEmpty() && folder.getChildFile (e.fileName).existsAsFile())
                entries[e.track.getUid()] = std::move (e);
        }
    }

    if (auto* obj = json["verified"].getDynamicObject())
        for (const auto& p : obj->getProperties())
            verified[p.name.toString()] = (juce::int64) p.value;
}

bool OfflineLocker::save() const
{
    juce::Array<juce::var> tracks;

    for (const auto& [uid, e] : entries)
    {
        auto v = toVar (e.track);
        v.getDynamicObject()->setProperty ("file", e.fileName);
        v.getDynamicObject()->setProperty ("added", e.added);
        tracks.add (v);
    }

    auto* v = new juce::DynamicObject();
    for (const auto& [provider, ms] : verified)
        v->setProperty (provider, ms);

    auto* root = new juce::DynamicObject();
    root->setProperty ("tracks", tracks);
    root->setProperty ("verified", juce::var (v));

    folder.createDirectory();
    return indexFile().replaceWithText (juce::JSON::toString (juce::var (root)));
}

//== Tracks ======================================================================
std::vector<StreamingTrack> OfflineLocker::getTracks (const juce::String& provider) const
{
    std::vector<const Entry*> list;
    for (const auto& [uid, e] : entries)
        if (e.track.provider == provider)
            list.push_back (&e);

    std::stable_sort (list.begin(), list.end(), [] (auto* a, auto* b) { return a->added > b->added; });

    std::vector<StreamingTrack> tracks;
    for (auto* e : list)
        tracks.push_back (e->track);
    return tracks;
}

int OfflineLocker::count (const juce::String& provider) const
{
    int n = 0;
    for (const auto& [uid, e] : entries)
        n += e.track.provider == provider ? 1 : 0;
    return n;
}

juce::File OfflineLocker::getFile (const juce::String& uid) const
{
    const auto it = entries.find (uid);
    return it != entries.end() ? folder.getChildFile (it->second.fileName) : juce::File();
}

juce::File OfflineLocker::makeTemporaryFile (const StreamingTrack& track) const
{
    folder.createDirectory();
    const auto safeId = juce::File::createLegalFileName (track.id.replaceCharacter ('/', '-')).substring (0, 60);
    return folder.getNonexistentChildFile (track.provider + "-" + safeId, ".part", false);
}

bool OfflineLocker::add (const StreamingTrack& track, const juce::File& downloaded, int limit, juce::String& error)
{
    const auto uid = track.getUid();

    if (! contains (uid) && count (track.provider) >= limit)
    {
        downloaded.deleteFile();
        error = "The offline library is full";
        return false;
    }

    remove (uid);

    const auto safeId = juce::File::createLegalFileName (track.id.replaceCharacter ('/', '-')).substring (0, 60);
    const auto target = folder.getNonexistentChildFile (track.provider + "-" + safeId,
                                                        "." + (track.fileExtension.isNotEmpty() ? track.fileExtension : juce::String ("mp3")),
                                                        false);
    folder.createDirectory();

    if (! downloaded.moveFileTo (target))
    {
        downloaded.deleteFile();
        error = "Cannot write " + target.getFullPathName();
        return false;
    }

    Entry e;
    e.track = track;
    e.track.streamUrls.clear(); // signed URLs expire; never stored
    e.fileName = target.getFileName();
    e.added = juce::Time::currentTimeMillis();
    entries[uid] = std::move (e);
    error.clear();
    return save();
}

bool OfflineLocker::remove (const juce::String& uid)
{
    const auto it = entries.find (uid);
    if (it == entries.end())
        return false;

    folder.getChildFile (it->second.fileName).deleteFile();
    entries.erase (it);
    save();
    return true;
}

void OfflineLocker::clear (const juce::String& provider)
{
    for (auto it = entries.begin(); it != entries.end();)
    {
        if (it->second.track.provider == provider)
        {
            folder.getChildFile (it->second.fileName).deleteFile();
            it = entries.erase (it);
        }
        else
        {
            ++it;
        }
    }

    // Unfinished downloads of that service.
    for (const auto& f : folder.findChildFiles (juce::File::findFiles, false, provider + "-*.part"))
        f.deleteFile();

    verified.erase (provider);
    save();
}

//== Subscription check ==========================================================
void OfflineLocker::setVerified (const juce::String& provider, juce::int64 nowMs)
{
    verified[provider] = nowMs;
    save();
}

juce::int64 OfflineLocker::getVerified (const juce::String& provider) const
{
    const auto it = verified.find (provider);
    return it != verified.end() ? it->second : 0;
}

bool OfflineLocker::isUsable (const juce::String& provider, juce::int64 nowMs) const
{
    const auto when = getVerified (provider);
    return when > 0 && nowMs >= when && nowMs - when < recheckDays * dayMs;
}

} // namespace bati
