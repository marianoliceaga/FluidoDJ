#pragma once

#include <juce_events/juce_events.h>

#include "audio/AudioEngine.h"
#include "streaming/OfflineLocker.h"
#include "streaming/StreamingProvider.h"

#include <array>
#include <map>
#include <memory>

namespace bati
{

/** The streaming providers, their requests and the downloads to the decks.

    Requests run on background threads and answer on the message thread. Loading a
    streamed track downloads the whole file to a private temporary folder, then loads
    it like a local file (the deck shows the download progress). Downloaded files are
    deleted as soon as no deck holds them, and the folder is emptied when the app
    starts and closes: streamed audio is never kept beyond the session. */
class StreamingService : private juce::ChangeListener
{
public:
    explicit StreamingService (AudioEngine&);
    ~StreamingService() override;

    const std::vector<std::unique_ptr<StreamingProvider>>& getProviders() const { return providers; }
    StreamingProvider* getProvider (const juce::String& id) const;

    /** Drag description prefix for streamed tracks dragged from the browser
        ("stream:" + StreamingTrack::getUid()). */
    static constexpr const char* dragPrefix = "stream:";

    /** A track from any result received in this session, by its uid. */
    const StreamingTrack* findTrack (const juce::String& uid) const;

    using ResultsCallback = std::function<void (StreamingResults)>;

    /** Runs a request in the background; the callback runs on the message thread
        (not at all if the service is gone by then). */
    void search (StreamingProvider&, const juce::String& query, int page, ResultsCallback);
    void getTrending (StreamingProvider&, const juce::String& genre, ResultsCallback);
    void searchStyle (StreamingProvider&, const StreamingProvider::StyleQuery&, ResultsCallback);

    /** Downloads one track to `destination`, trying each of its stream URLs. Blocks: call it
        from a background thread. False if none worked (or `cancel` became true). */
    static bool downloadTo (StreamingProvider&, const StreamingTrack&, const juce::File& destination,
                            const std::atomic<bool>* cancel = nullptr);

    /** Downloads the track and loads it on the deck. Replaces any download running
        for that deck. */
    void loadOnDeck (int deckIndex, const StreamingTrack&);

    /** Called on the message thread when a download fails (deck, message). */
    std::function<void (int, juce::String)> onDownloadFailed;

    //== Accounts and the offline library ==========================================
    /** Answers on the message thread: ok, or the error. */
    using DoneCallback = std::function<void (bool, juce::String)>;

    /** Signs in through the browser, then confirms the plan. */
    void signIn (StreamingProvider&, DoneCallback);

    /** Asks the service for the plan again. A plan without offline (or a revoked sign-in)
        deletes that service's offline tracks; a confirmed one keeps them usable for
        OfflineLocker::recheckDays. Without a connection nothing changes. */
    void checkAccount (StreamingProvider&, DoneCallback);

    /** Forgets the sign-in and deletes the service's offline tracks. */
    void signOut (StreamingProvider&);

    /** Called on the message thread when a sign-in, a plan or the offline library changed. */
    std::function<void()> onAccountsChanged;

    /** The offline tracks of a service while its subscription check is recent; empty otherwise. */
    std::vector<StreamingTrack> getOfflineTracks (const StreamingProvider&) const;
    bool isOffline (const StreamingTrack&) const;
    bool canSaveOffline (const StreamingProvider&) const;

    /** Downloads the track into the offline library (up to the plan's limit). */
    void saveOffline (const StreamingTrack&, DoneCallback);
    void removeOffline (const StreamingTrack&);

    /** %APPDATA%\FluidoDJ\Offline */
    static juce::File getOfflineFolder();

    /** The folder for downloads (temporary, emptied at start and exit). */
    static juce::File getCacheFolder();

    /** The details given to the deck for a streamed track. */
    static TrackInfo makeTrackInfo (const StreamingTrack&, const juce::String& providerName);

private:
    class Download;

    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    void cancelDownload (int deckIndex);
    void downloadFinished (int deckIndex, int id, const juce::File&, bool ok, const juce::String& error);
    void deleteUnusedFiles();
    void deliver (StreamingResults&&, const ResultsCallback&);
    void run (std::function<StreamingResults()> request, ResultsCallback);
    void runAccount (std::function<bool (juce::String&)> request, StreamingProvider&, DoneCallback);
    void accountChecked (StreamingProvider&, bool ok, const juce::String& error);
    bool offlineUsable (const StreamingTrack&) const;

    std::map<juce::String, StreamingTrack> known; // every track received, by uid

    AudioEngine& engine;
    std::vector<std::unique_ptr<StreamingProvider>> providers;
    OfflineLocker locker { getOfflineFolder() };
    juce::ThreadPool requests { juce::ThreadPoolOptions{}.withThreadName ("Streaming requests").withNumberOfThreads (2) };
    juce::ThreadPool downloads { juce::ThreadPoolOptions{}.withThreadName ("Streaming downloads").withNumberOfThreads (2) };

    // The download running for each deck (jobs are owned and deleted by the pool).
    std::array<Download*, AudioEngine::numDecks> active {};
    std::array<int, AudioEngine::numDecks> activeIds {};
    std::array<juce::File, AudioEngine::numDecks> activeFiles;
    std::array<TrackInfo, AudioEngine::numDecks> activeInfo;
    std::array<juce::File, AudioEngine::numDecks> decoding;  // downloaded, being decoded
    bool loadingOwnFile = false;

    JUCE_DECLARE_WEAK_REFERENCEABLE (StreamingService)
    JUCE_DECLARE_NON_COPYABLE (StreamingService)
};

} // namespace bati
