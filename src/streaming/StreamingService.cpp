#include "streaming/StreamingService.h"

#include "streaming/ArchiveProvider.h"
#include "streaming/AudiusProvider.h"
#include "streaming/BeatportProvider.h"

#ifndef FLUIDODJ_BEATPORT
 #define FLUIDODJ_BEATPORT 0
#endif
#ifndef FLUIDODJ_BEATPORT_CLIENT_ID
 #define FLUIDODJ_BEATPORT_CLIENT_ID ""
#endif

namespace bati
{

namespace
{
    constexpr int connectTimeoutMs = 15000;

    void emptyFolder (const juce::File& folder)
    {
        for (const auto& f : folder.findChildFiles (juce::File::findFiles, false))
            f.deleteFile();
    }
}

//== Download ====================================================================
/** Downloads one track to a file, trying each URL until one works. */
class StreamingService::Download : public juce::ThreadPoolJob
{
public:
    Download (StreamingService& s, int deck, int downloadId, juce::StringArray urlsToTry, juce::File target)
        : juce::ThreadPoolJob ("Streaming download"),
          weakService (&s), deckIndex (deck), id (downloadId), urls (std::move (urlsToTry)), file (std::move (target))
    {
    }

    JobStatus runJob() override
    {
        juce::String error = "No source";

        for (const auto& url : urls)
        {
            if (shouldExit())
                break;

            if (fetch (url, error))
            {
                report (true, {});
                return jobHasFinished;
            }

            file.deleteFile();
        }

        file.deleteFile();
        report (false, shouldExit() ? juce::String() : error);
        return jobHasFinished;
    }

private:
    bool fetch (const juce::String& url, juce::String& error)
    {
        int status = 0;
        auto stream = juce::URL (url).createInputStream (juce::URL::InputStreamOptions (juce::URL::ParameterHandling::inAddress)
                                                             .withConnectionTimeoutMs (connectTimeoutMs)
                                                             .withNumRedirectsToFollow (5)
                                                             .withExtraHeaders ("User-Agent: FluidoDJ")
                                                             .withStatusCode (&status));
        if (stream == nullptr)
        {
            error = "No connection";
            return false;
        }

        // A file of the offline library has no HTTP status.
        if (status != 200 && status != 206 && ! url.startsWith ("file:"))
        {
            error = "HTTP " + juce::String (status);
            return false;
        }

        std::unique_ptr<juce::FileOutputStream> out (file.createOutputStream());
        if (out == nullptr || ! out->openedOk())
        {
            error = "Cannot write " + file.getFullPathName();
            return false;
        }

        const auto total = stream->getTotalLength();
        juce::int64 received = 0;
        int lastPercent = -1;
        juce::HeapBlock<char> buffer (64 * 1024);

        while (! shouldExit())
        {
            const auto n = stream->read (buffer, 64 * 1024);
            if (n <= 0)
                break;

            if (! out->write (buffer, (size_t) n))
            {
                error = "Disk full?";
                return false;
            }

            received += n;

            if (total > 0)
                if (const auto percent = (int) (100 * received / total); percent != lastPercent)
                {
                    lastPercent = percent;
                    progress ((float) received / (float) total);
                }
        }

        out->flush();

        if (shouldExit())
            return false;

        if (received == 0 || (total > 0 && received < total))
        {
            error = "Download interrupted";
            return false;
        }

        return true;
    }

    void progress (float value)
    {
        juce::MessageManager::callAsync ([weak = weakService, deck = deckIndex, downloadId = id, value]
        {
            if (auto* service = weak.get(); service != nullptr && service->active[(size_t) deck] != nullptr
                                            && service->activeIds[(size_t) deck] == downloadId)
                service->engine.getDeck (deck).setDownloadProgress (value);
        });
    }

    void report (bool ok, const juce::String& error)
    {
        juce::MessageManager::callAsync ([weak = weakService, deck = deckIndex, downloadId = id, ok, error, f = file]
        {
            if (auto* service = weak.get())
                service->downloadFinished (deck, downloadId, f, ok, error);
        });
    }

    juce::WeakReference<StreamingService> weakService;
    const int deckIndex, id;
    const juce::StringArray urls;
    const juce::File file;
};

//== StreamingService ============================================================
StreamingService::StreamingService (AudioEngine& e)
    : engine (e)
{
    providers.push_back (std::make_unique<AudiusProvider>());
    providers.push_back (std::make_unique<ArchiveProvider>());

   #if FLUIDODJ_BEATPORT
    // Only in builds made with the partner credentials (docs/BEATPORT.md).
    BeatportProvider::Config beatport;
    beatport.clientId = FLUIDODJ_BEATPORT_CLIENT_ID;
    beatport.tokenFile = juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
                             .getChildFile ("FluidoDJ").getChildFile ("beatport.token");
    providers.push_back (std::make_unique<BeatportProvider> (std::move (beatport)));
   #endif

    // Confirm the plans of the accounts signed in last time (the offline library needs it).
    for (const auto& p : providers)
        if (p->needsAccount() && p->getAccount().signedIn)
            checkAccount (*p, nullptr);

    // Leftovers of a session that did not close normally.
    getCacheFolder().createDirectory();
    emptyFolder (getCacheFolder());

    for (int d = 0; d < AudioEngine::numDecks; ++d)
        engine.getDeck (d).addChangeListener (this);

    // Any other load on a deck (local file, another streamed track) replaces the
    // download running for it.
    engine.onLoadStarted = [this] (int deck)
    {
        if (! loadingOwnFile)
        {
            cancelDownload (deck);
            decoding[(size_t) deck] = juce::File();
        }
    };
}

StreamingService::~StreamingService()
{
    engine.onLoadStarted = nullptr;

    for (int d = 0; d < AudioEngine::numDecks; ++d)
        engine.getDeck (d).removeChangeListener (this);

    for (const auto& p : providers)
        p->cancelSignIn();

    active.fill (nullptr);
    downloads.removeAllJobs (true, 3000);
    requests.removeAllJobs (true, 3000);
    emptyFolder (getCacheFolder());
    getCacheFolder().deleteRecursively();
}

juce::File StreamingService::getCacheFolder()
{
    return juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("FluidoDJ-streaming");
}

StreamingProvider* StreamingService::getProvider (const juce::String& id) const
{
    for (const auto& p : providers)
        if (p->getId() == id)
            return p.get();

    return nullptr;
}

TrackInfo StreamingService::makeTrackInfo (const StreamingTrack& track, const juce::String& providerName)
{
    TrackInfo info;
    info.artist    = track.artist;
    info.title     = track.title;
    info.bpm       = track.bpm;
    info.key       = track.key;
    info.genre     = track.genre;
    info.duration  = track.duration;
    info.source    = providerName;
    info.sourceUrl = track.pageUrl;
    return info;
}

//== Requests ====================================================================
void StreamingService::search (StreamingProvider& provider, const juce::String& query, int page, ResultsCallback callback)
{
    run ([&provider, query, page] { return provider.search (query, page); }, std::move (callback));
}

void StreamingService::getTrending (StreamingProvider& provider, const juce::String& genre, ResultsCallback callback)
{
    run ([&provider, genre] { return provider.getTrending (genre); }, std::move (callback));
}

void StreamingService::searchStyle (StreamingProvider& provider, const StreamingProvider::StyleQuery& query, ResultsCallback callback)
{
    run ([&provider, query] { return provider.searchStyle (query); }, std::move (callback));
}

void StreamingService::run (std::function<StreamingResults()> request, ResultsCallback callback)
{
    requests.addJob ([weak = juce::WeakReference<StreamingService> (this), request = std::move (request), callback = std::move (callback)]
    {
        auto results = request();

        juce::MessageManager::callAsync ([weak, results = std::move (results), callback]() mutable
        {
            if (auto* service = weak.get())
                service->deliver (std::move (results), callback);
        });
    });
}

void StreamingService::deliver (StreamingResults&& results, const ResultsCallback& callback)
{
    for (auto& t : results.tracks)
    {
        if (offlineUsable (t))
            t.playable = true; // played from the offline library
        known[t.getUid()] = t;
    }

    callback (std::move (results));
}

const StreamingTrack* StreamingService::findTrack (const juce::String& uid) const
{
    const auto it = known.find (uid);
    return it != known.end() ? &it->second : nullptr;
}

//== Accounts ====================================================================
void StreamingService::runAccount (std::function<bool (juce::String&)> request, StreamingProvider& provider, DoneCallback callback)
{
    requests.addJob ([weak = juce::WeakReference<StreamingService> (this), request = std::move (request), &provider,
                      callback = std::move (callback)]
    {
        juce::String error;
        const auto ok = request (error);

        juce::MessageManager::callAsync ([weak, &provider, ok, error, callback]
        {
            if (auto* service = weak.get())
            {
                service->accountChecked (provider, ok, error);
                if (callback != nullptr)
                    callback (ok, error);
            }
        });
    });
}

void StreamingService::signIn (StreamingProvider& provider, DoneCallback callback)
{
    runAccount ([&provider] (juce::String& error) { return provider.signIn (error); }, provider, std::move (callback));
}

void StreamingService::checkAccount (StreamingProvider& provider, DoneCallback callback)
{
    runAccount ([&provider] (juce::String& error) { return provider.refreshAccount (error); }, provider, std::move (callback));
}

void StreamingService::accountChecked (StreamingProvider& provider, bool ok, const juce::String& error)
{
    const auto account = provider.getAccount();

    if (ok && account.signedIn)
    {
        if (account.offlineLimit > 0)
            locker.setVerified (provider.getId(), juce::Time::currentTimeMillis());
        else
            locker.clear (provider.getId()); // the plan no longer allows offline
    }
    else if (! ok && error == "Sign in to " + provider.getName())
    {
        provider.signOut(); // the service no longer accepts the sign-in
        locker.clear (provider.getId());
    }

    if (onAccountsChanged != nullptr)
        onAccountsChanged();
}

void StreamingService::signOut (StreamingProvider& provider)
{
    provider.signOut();
    locker.clear (provider.getId());

    if (onAccountsChanged != nullptr)
        onAccountsChanged();
}

//== Offline library =============================================================
juce::File StreamingService::getOfflineFolder()
{
    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("FluidoDJ").getChildFile ("Offline");
}

bool StreamingService::offlineUsable (const StreamingTrack& track) const
{
    return locker.contains (track.getUid()) && locker.isUsable (track.provider, juce::Time::currentTimeMillis());
}

std::vector<StreamingTrack> StreamingService::getOfflineTracks (const StreamingProvider& provider) const
{
    if (! locker.isUsable (provider.getId(), juce::Time::currentTimeMillis()))
        return {};

    auto tracks = locker.getTracks (provider.getId());
    for (auto& t : tracks)
        t.playable = true;
    return tracks;
}

bool StreamingService::isOffline (const StreamingTrack& track) const
{
    return locker.contains (track.getUid());
}

bool StreamingService::canSaveOffline (const StreamingProvider& provider) const
{
    return provider.getAccount().offlineLimit > 0 && locker.isUsable (provider.getId(), juce::Time::currentTimeMillis());
}

void StreamingService::saveOffline (const StreamingTrack& track, DoneCallback callback)
{
    auto* provider = getProvider (track.provider);
    if (provider == nullptr || ! canSaveOffline (*provider))
    {
        if (callback != nullptr)
            callback (false, "Offline is not available");
        return;
    }

    const auto limit = provider->getAccount().offlineLimit;
    if (! isOffline (track) && locker.count (track.provider) >= limit)
    {
        if (callback != nullptr)
            callback (false, "The offline library is full");
        return;
    }

    const auto target = locker.makeTemporaryFile (track);

    downloads.addJob ([weak = juce::WeakReference<StreamingService> (this), provider, track, target, limit, callback]
    {
        const auto ok = downloadTo (*provider, track, target);

        juce::MessageManager::callAsync ([weak, track, target, limit, ok, callback]
        {
            auto* service = weak.get();
            if (service == nullptr)
            {
                target.deleteFile();
                return;
            }

            juce::String error = "Could not download the track";
            const auto added = ok && service->locker.add (track, target, limit, error);
            if (! ok)
                target.deleteFile();

            if (service->onAccountsChanged != nullptr)
                service->onAccountsChanged();
            if (callback != nullptr)
                callback (added, added ? juce::String() : error);
        });
    });
}

void StreamingService::removeOffline (const StreamingTrack& track)
{
    if (locker.remove (track.getUid()) && onAccountsChanged != nullptr)
        onAccountsChanged();
}

//== Downloads ===================================================================
void StreamingService::loadOnDeck (int deckIndex, const StreamingTrack& track)
{
    auto* provider = getProvider (track.provider);
    const auto fromLocker = offlineUsable (track);

    if (provider == nullptr || ! juce::isPositiveAndBelow (deckIndex, AudioEngine::numDecks) || ! (track.playable || fromLocker))
        return;

    if (! engine.acceptsLoad (deckIndex))
        return;

    cancelDownload (deckIndex);
    decoding[(size_t) deckIndex] = juce::File();

    static int nextId = 0;
    const auto id = ++nextId;

    getCacheFolder().createDirectory();
    // A short legal name; the number makes it unique.
    const auto safeId = juce::File::createLegalFileName (track.id.replaceCharacter ('/', '-')).substring (0, 60);
    const auto extension = track.fileExtension.isNotEmpty() ? track.fileExtension : juce::String ("mp3");
    const auto file = getCacheFolder().getChildFile (track.provider + "-" + safeId + "-" + juce::String (id) + "." + extension);

    auto& deck = engine.getDeck (deckIndex);
    deck.setPlaying (false);
    deck.setLoading (true);
    deck.setDownloadProgress (0.0f);

    // A track of the offline library is copied from there (the deck only ever holds the
    // session copy, deleted as usual).
    const auto urls = fromLocker ? juce::StringArray { juce::URL (locker.getFile (track.getUid())).toString (false) }
                                 : provider->getStreamUrls (track);
    auto* job = new Download (*this, deckIndex, id, urls, file);
    active[(size_t) deckIndex] = job;
    activeIds[(size_t) deckIndex] = id;
    activeFiles[(size_t) deckIndex] = file;
    activeInfo[(size_t) deckIndex] = makeTrackInfo (track, provider->getName());
    downloads.addJob (job, true);
}

void StreamingService::cancelDownload (int deckIndex)
{
    auto*& job = active[(size_t) deckIndex];
    if (job == nullptr)
        return;

    downloads.removeJob (job, true, 0); // asks it to stop; it deletes its partial file
    job = nullptr;
    activeIds[(size_t) deckIndex] = 0;
    activeFiles[(size_t) deckIndex] = juce::File();
}

void StreamingService::downloadFinished (int deckIndex, int id, const juce::File& file, bool ok, const juce::String& error)
{
    if (active[(size_t) deckIndex] == nullptr || activeIds[(size_t) deckIndex] != id)
    {
        file.deleteFile(); // cancelled or replaced meanwhile
        return;
    }

    active[(size_t) deckIndex] = nullptr;
    activeIds[(size_t) deckIndex] = 0;
    activeFiles[(size_t) deckIndex] = juce::File();
    auto& deck = engine.getDeck (deckIndex);

    if (! ok)
    {
        file.deleteFile();
        deck.setLoading (false);
        if (onDownloadFailed != nullptr && error.isNotEmpty())
            onDownloadFailed (deckIndex, error);
        return;
    }

    // Play was pressed on the deck's old track during the download.
    if (! engine.acceptsLoad (deckIndex))
    {
        file.deleteFile();
        deck.setLoading (false);
        return;
    }

    decoding[(size_t) deckIndex] = file;
    const juce::ScopedValueSetter<bool> own (loadingOwnFile, true);
    engine.loadTrack (deckIndex, file, activeInfo[(size_t) deckIndex]);
}

void StreamingService::changeListenerCallback (juce::ChangeBroadcaster*)
{
    // A decode finished (or failed): the file is now held by the deck, or unused.
    for (int d = 0; d < AudioEngine::numDecks; ++d)
    {
        if (! engine.getDeck (d).isLoading())
            decoding[(size_t) d] = juce::File();
    }

    deleteUnusedFiles();
}

void StreamingService::deleteUnusedFiles()
{
    const auto folder = getCacheFolder();

    for (const auto& f : folder.findChildFiles (juce::File::findFiles, false))
    {
        bool used = false;

        for (int d = 0; d < AudioEngine::numDecks && ! used; ++d)
        {
            const auto track = engine.getDeck (d).getTrack();
            used = (track != nullptr && track->file == f)
                || decoding[(size_t) d] == f
                || activeFiles[(size_t) d] == f;
        }

        if (! used)
            f.deleteFile();
    }
}

bool StreamingService::downloadTo (StreamingProvider& provider, const StreamingTrack& track, const juce::File& destination,
                                   const std::atomic<bool>* cancel)
{
    const auto cancelled = [cancel] { return cancel != nullptr && cancel->load(); };

    for (const auto& url : provider.getStreamUrls (track))
    {
        if (cancelled())
            break;

        int status = 0;
        auto stream = juce::URL (url).createInputStream (juce::URL::InputStreamOptions (juce::URL::ParameterHandling::inAddress)
                                                             .withConnectionTimeoutMs (connectTimeoutMs)
                                                             .withNumRedirectsToFollow (5)
                                                             .withExtraHeaders ("User-Agent: FluidoDJ")
                                                             .withStatusCode (&status));
        if (stream == nullptr || (status != 200 && status != 206))
            continue;

        destination.deleteFile();
        juce::int64 received = 0;
        const auto total = stream->getTotalLength();

        {
            std::unique_ptr<juce::FileOutputStream> out (destination.createOutputStream());
            if (out == nullptr || ! out->openedOk())
                return false;

            juce::HeapBlock<char> buffer (64 * 1024);

            while (! cancelled())
            {
                const auto n = stream->read (buffer, 64 * 1024);
                if (n <= 0)
                    break;

                if (! out->write (buffer, (size_t) n))
                    return false;

                received += n;
            }
        }

        if (! cancelled() && received > 0 && (total <= 0 || received >= total))
            return true;

        destination.deleteFile();
    }

    destination.deleteFile();
    return false;
}

} // namespace bati
