#pragma once

#include <juce_core/juce_core.h>

namespace bati::oauth
{

/** OAuth 2.0 sign-in for desktop apps: the authorization code flow with PKCE (RFC 7636)
    and a loopback redirect (RFC 8252). The user signs in on the service's own page in
    their browser; the app never sees the password. */

/** Tokens returned by the service. */
struct Token
{
    juce::String accessToken, refreshToken, scope;
    juce::int64 expiresAt = 0; // ms since epoch, 0 = unknown

    bool isValid() const { return accessToken.isNotEmpty(); }

    /** True when the access token is gone or expires within a minute. */
    bool needsRefresh (juce::int64 nowMs) const { return ! isValid() || (expiresAt > 0 && nowMs > expiresAt - 60000); }

    juce::String toJson() const;
    static Token fromJson (const juce::String&);
};

/** A random code verifier: 64 characters from the unreserved set. */
juce::String makeVerifier (juce::Random&);

/** BASE64URL(SHA256(verifier)) without padding. */
juce::String makeChallenge (const juce::String& verifier);

/** Base64url without padding. */
juce::String base64Url (const void* data, size_t size);

/** The page the user signs in on. */
juce::URL authoriseUrl (const juce::String& authoriseEndpoint, const juce::String& clientId,
                        const juce::String& redirectUri, const juce::String& scope,
                        const juce::String& state, const juce::String& challenge);

/** Parses a token endpoint answer. `nowMs` turns expires_in into expiresAt. Sets the error
    (the service's "error_description" or "error") and returns an invalid token on failure. */
Token parseTokenResponse (const juce::var& json, juce::int64 nowMs, juce::String& error);

/** The code and state in a redirect request line ("GET /callback?code=..&state=.. HTTP/1.1").
    Sets the error when the service sent one ("access_denied") or the line is not a callback. */
struct Callback
{
    juce::String code, state, error;
};
Callback parseCallback (const juce::String& requestLine, const juce::String& path);

/** POSTs a form to the token endpoint and parses the answer. Blocks. */
Token requestToken (const juce::String& tokenEndpoint, const juce::StringPairArray& form, juce::String& error);

/** Runs the whole sign-in: listens on 127.0.0.1:port, opens the browser on the service's
    page, waits for the redirect (up to timeoutMs, or until `cancel`) and exchanges the code.
    Blocks: call it from a background thread. */
struct Client
{
    juce::String authoriseEndpoint, tokenEndpoint, clientId, scope;
    int redirectPort = 0;
    juce::String redirectPath { "/callback" };

    juce::String redirectUri() const { return "http://127.0.0.1:" + juce::String (redirectPort) + redirectPath; }
};

Token signIn (const Client&, juce::String& error, int timeoutMs = 180000, const std::atomic<bool>* cancel = nullptr);

/** Gets a new access token from a refresh token. Blocks. */
Token refresh (const Client&, const juce::String& refreshToken, juce::String& error);

} // namespace bati::oauth
