#include "streaming/OAuth.h"

#include <juce_cryptography/juce_cryptography.h>

namespace bati::oauth
{

namespace
{
    constexpr int httpTimeoutMs = 15000;

    juce::String formEncode (const juce::StringPairArray& form)
    {
        juce::StringArray parts;
        for (const auto& key : form.getAllKeys())
            parts.add (juce::URL::addEscapeChars (key, true) + "=" + juce::URL::addEscapeChars (form[key], true));
        return parts.joinIntoString ("&");
    }

    /** The value of one query parameter ("a=1&b=2", "b" -> "2"), unescaped. */
    juce::String queryValue (const juce::String& query, const juce::String& name)
    {
        for (const auto& part : juce::StringArray::fromTokens (query, "&", {}))
            if (part.upToFirstOccurrenceOf ("=", false, false) == name)
                return juce::URL::removeEscapeChars (part.fromFirstOccurrenceOf ("=", false, false).replaceCharacter ('+', ' '));
        return {};
    }

    void answerBrowser (juce::StreamingSocket& socket, bool ok)
    {
        const juce::String body = ok ? "<html><body style=\"font-family:sans-serif\"><h2>FluidoDJ</h2>"
                                       "<p>Listo. Ya pod&eacute;s volver a FluidoDJ.<br>Done. You can go back to FluidoDJ.</p></body></html>"
                                     : "<html><body style=\"font-family:sans-serif\"><h2>FluidoDJ</h2>"
                                       "<p>No se pudo iniciar sesi&oacute;n.<br>Sign-in failed.</p></body></html>";
        const auto response = "HTTP/1.1 200 OK\r\nContent-Type: text/html; charset=utf-8\r\nConnection: close\r\nContent-Length: "
                            + juce::String ((int) body.getNumBytesAsUTF8()) + "\r\n\r\n" + body;
        socket.write (response.toRawUTF8(), (int) response.getNumBytesAsUTF8());
    }

    /** Reads the first line of an HTTP request. */
    juce::String readRequestLine (juce::StreamingSocket& socket)
    {
        juce::MemoryBlock data;
        char buffer[1024];

        for (int i = 0; i < 16 && data.getSize() < 16384; ++i)
        {
            if (socket.waitUntilReady (true, 2000) != 1)
                break;
            const auto n = socket.read (buffer, sizeof (buffer), false);
            if (n <= 0)
                break;
            data.append (buffer, (size_t) n);
            if (data.toString().contains ("\r\n"))
                break;
        }

        return data.toString().upToFirstOccurrenceOf ("\r\n", false, false);
    }
}

//== Token =======================================================================
juce::String Token::toJson() const
{
    auto* o = new juce::DynamicObject();
    o->setProperty ("access_token", accessToken);
    o->setProperty ("refresh_token", refreshToken);
    o->setProperty ("scope", scope);
    o->setProperty ("expires_at", expiresAt);
    return juce::JSON::toString (juce::var (o), true);
}

Token Token::fromJson (const juce::String& text)
{
    const auto json = juce::JSON::parse (text);
    Token t;
    t.accessToken  = json["access_token"].toString();
    t.refreshToken = json["refresh_token"].toString();
    t.scope        = json["scope"].toString();
    t.expiresAt    = (juce::int64) json["expires_at"];
    return t;
}

//== PKCE ========================================================================
juce::String base64Url (const void* data, size_t size)
{
    return juce::Base64::toBase64 (data, size).replaceCharacter ('+', '-').replaceCharacter ('/', '_').trimCharactersAtEnd ("=");
}

juce::String makeVerifier (juce::Random& random)
{
    static constexpr const char* chars = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-._~";
    juce::String s;
    for (int i = 0; i < 64; ++i)
        s += juce::String::charToString ((juce::juce_wchar) chars[random.nextInt (66)]);
    return s;
}

juce::String makeChallenge (const juce::String& verifier)
{
    const juce::SHA256 hash (verifier.toRawUTF8(), verifier.getNumBytesAsUTF8());
    const auto raw = hash.getRawData();
    return base64Url (raw.getData(), raw.getSize());
}

juce::URL authoriseUrl (const juce::String& endpoint, const juce::String& clientId, const juce::String& redirectUri,
                        const juce::String& scope, const juce::String& state, const juce::String& challenge)
{
    auto url = juce::URL (endpoint)
                   .withParameter ("response_type", "code")
                   .withParameter ("client_id", clientId)
                   .withParameter ("redirect_uri", redirectUri)
                   .withParameter ("state", state)
                   .withParameter ("code_challenge", challenge)
                   .withParameter ("code_challenge_method", "S256");
    if (scope.isNotEmpty())
        url = url.withParameter ("scope", scope);
    return url;
}

//== Responses ===================================================================
Token parseTokenResponse (const juce::var& json, juce::int64 nowMs, juce::String& error)
{
    Token t;

    if (! json.isObject())
    {
        error = "Invalid response";
        return t;
    }

    if (json.hasProperty ("error"))
    {
        error = json["error_description"].toString().isNotEmpty() ? json["error_description"].toString() : json["error"].toString();
        return t;
    }

    t.accessToken  = json["access_token"].toString();
    t.refreshToken = json["refresh_token"].toString();
    t.scope        = json["scope"].toString();

    if (json.hasProperty ("expires_in"))
        t.expiresAt = nowMs + (juce::int64) (double) json["expires_in"] * 1000;

    if (! t.isValid())
        error = "Invalid response";
    else
        error.clear();

    return t;
}

Callback parseCallback (const juce::String& requestLine, const juce::String& path)
{
    Callback c;
    const auto target = requestLine.fromFirstOccurrenceOf ("GET ", false, false).upToFirstOccurrenceOf (" ", false, false);

    if (! requestLine.startsWith ("GET ") || target.upToFirstOccurrenceOf ("?", false, false) != path)
    {
        c.error = "Not a sign-in answer";
        return c;
    }

    const auto query = target.fromFirstOccurrenceOf ("?", false, false);
    c.code  = queryValue (query, "code");
    c.state = queryValue (query, "state");

    if (const auto e = queryValue (query, "error"); e.isNotEmpty())
        c.error = e;
    else if (c.code.isEmpty())
        c.error = "No code";

    return c;
}

//== Requests ====================================================================
Token requestToken (const juce::String& endpoint, const juce::StringPairArray& form, juce::String& error)
{
    int status = 0;
    auto stream = juce::URL (endpoint)
                      .withPOSTData (formEncode (form))
                      .createInputStream (juce::URL::InputStreamOptions (juce::URL::ParameterHandling::inPostData)
                                              .withConnectionTimeoutMs (httpTimeoutMs)
                                              .withStatusCode (&status)
                                              .withExtraHeaders ("Content-Type: application/x-www-form-urlencoded\r\n"
                                                                 "Accept: application/json\r\nUser-Agent: FluidoDJ"));
    if (stream == nullptr)
    {
        error = "No connection";
        return {};
    }

    const auto body = stream->readEntireStreamAsString();
    auto token = parseTokenResponse (juce::JSON::parse (body), juce::Time::currentTimeMillis(), error);

    if (status != 200 && error.isEmpty())
        error = "HTTP " + juce::String (status);

    return status == 200 ? token : Token {};
}

Token signIn (const Client& client, juce::String& error, int timeoutMs, const std::atomic<bool>* cancel)
{
    juce::Random random;
    const auto verifier = makeVerifier (random);
    const auto state = makeVerifier (random).substring (0, 24);

    juce::StreamingSocket listener;
    if (! listener.createListener (client.redirectPort, "127.0.0.1"))
    {
        error = "Port " + juce::String (client.redirectPort) + " is busy";
        return {};
    }

    if (! authoriseUrl (client.authoriseEndpoint, client.clientId, client.redirectUri(), client.scope, state,
                        makeChallenge (verifier)).launchInDefaultBrowser())
    {
        error = "Cannot open the browser";
        return {};
    }

    const auto deadline = juce::Time::getMillisecondCounter() + (juce::uint32) timeoutMs;

    while (juce::Time::getMillisecondCounter() < deadline && ! (cancel != nullptr && cancel->load()))
    {
        if (listener.waitUntilReady (true, 500) != 1)
            continue;

        std::unique_ptr<juce::StreamingSocket> connection (listener.waitForNextConnection());
        if (connection == nullptr)
            continue;

        const auto callback = parseCallback (readRequestLine (*connection), client.redirectPath);

        if (callback.error == "Not a sign-in answer")
        {
            answerBrowser (*connection, false); // e.g. the browser asking for a favicon
            continue;
        }

        const auto ok = callback.error.isEmpty() && callback.state == state;
        answerBrowser (*connection, ok);

        if (! ok)
        {
            error = callback.error.isNotEmpty() ? callback.error : juce::String ("Sign-in answer did not match");
            return {};
        }

        juce::StringPairArray form;
        form.set ("grant_type", "authorization_code");
        form.set ("code", callback.code);
        form.set ("redirect_uri", client.redirectUri());
        form.set ("client_id", client.clientId);
        form.set ("code_verifier", verifier);
        return requestToken (client.tokenEndpoint, form, error);
    }

    error = "Sign-in cancelled";
    return {};
}

Token refresh (const Client& client, const juce::String& refreshToken, juce::String& error)
{
    juce::StringPairArray form;
    form.set ("grant_type", "refresh_token");
    form.set ("refresh_token", refreshToken);
    form.set ("client_id", client.clientId);
    auto token = requestToken (client.tokenEndpoint, form, error);

    if (token.isValid() && token.refreshToken.isEmpty())
        token.refreshToken = refreshToken; // the service kept the old one
    return token;
}

} // namespace bati::oauth
