// haven-io: the rules that protect the web interface and API, without hardware (tested on the PC).
// network/web_server.cpp applies them to each request (middleware and upload callbacks).
//
// 1. CSRF: every request that changes something (/api/*, not GET) must carry the
//    X-Haven-Request header. A page from another site cannot add it without a CORS check
//    that the board never accepts.
// 2. DNS rebinding: the API and /ws answer only to a local name or an IP address.
// 3. /ws: a page from another site cannot open the live stream (Origin checked).
// 4. Password (Digest): the board keeps the nonces it gave and the request counters ("nc")
//    already used, so a captured request cannot be sent again (audit S3). The path signed by
//    the browser must be the path asked. Basic authentication is refused.
// 5. Setup network: only the Wi-Fi pages; once a web password is chosen, the Wi-Fi API asks
//    for it there too (audit S2: anyone nearby could move the board to another network).
#ifndef WEB_AUTH_LOGIC_H
#define WEB_AUTH_LOGIC_H

#include <cstdint>
#include <string>

namespace webauth {

// Name without the port ("Haven-io.local:80" -> "haven-io.local"), in lower case.
std::string hostWithoutPort(const std::string &host);

// A rebinding attack needs a public domain name: an IP address, a name without a dot or a
// name of the local network is safe.
bool isLocalHost(const std::string &hostHeader);

// Paths reachable from the setup network (everything else is redirected to the setup page).
bool isSetupPortalPathAllowed(const std::string &url);

// What the server knows about a request, gathered by web_server.cpp.
struct RequestFacts {
    std::string url;          // path, without the query
    bool setupPortal = false; // arrived through the setup network
    bool changes = false;     // not GET or HEAD
    bool hostLocal = false;   // isLocalHost(Host)
    bool passwordSet = false; // a web password is chosen
    bool guest = false;       // guest page, on, asked from the home network
    bool passwordOk = false;  // valid Digest login (checked only when needed)
    bool requestHeader = false;  // X-Haven-Request present
    bool sameOrigin = true;   // WebSocket: Origin is this board
};

enum class Verdict { Allow, BadPath, UnknownHost, NeedPassword, MissingHeader, Forbidden };

// True when the answer depends on the password (the caller checks it only then).
bool needsPassword(const RequestFacts &facts);

// Decision for a request, the same in the middleware and in the upload callbacks.
Verdict check(const RequestFacts &facts);

// Fields of a Digest Authorization header (after "Digest ").
struct DigestFields {
    std::string username, realm, nonce, uri, response, qop, nc, cnonce;
};

// False when the header is not Digest or misses a field the board needs (qop=auth and nc).
bool parseDigestHeader(const std::string &header, DigestFields &out);

// The path signed by the browser ("/api/logs?since=5") is the path asked ("/api/logs").
bool digestUriMatches(const std::string &signedUri, const std::string &path);

// Nonces given by the board, and the request counters already used with each one.
class DigestNonces {
public:
    enum class Result { Ok, Stale, Replayed };

    static constexpr int SLOTS = 8;                    // browsers or tabs logged in at once
    static constexpr uint32_t LIFETIME_MS = 10 * 60 * 1000;  // then the browser gets a new one
    static constexpr uint32_t WINDOW = 64;             // counters that may arrive out of order

    // Remembers a new nonce (random text made by the caller); the oldest one is forgotten.
    void issue(const std::string &nonce, uint32_t nowMs);
    // Would this counter be accepted? (Nothing is remembered: upload callbacks ask first.)
    Result peek(const std::string &nonce, const std::string &ncHex, uint32_t nowMs) const;
    // Accepts the counter once: the same request sent again is Replayed.
    Result use(const std::string &nonce, const std::string &ncHex, uint32_t nowMs);

private:
    struct Slot {
        std::string nonce;
        uint32_t issuedMs = 0;
        uint32_t highest = 0;   // highest counter used
        uint64_t seen = 0;      // bit i: counter (highest - i) used
    };
    Slot slots_[SLOTS];
    int next_ = 0;

    int find(const std::string &nonce, uint32_t nowMs) const;  // slot index, -1: unknown or too old
    static Result checkCounter(const Slot &slot, uint32_t nc);
};

// "8" hex digits of a Digest counter; 0 when it is not a counter.
uint32_t parseNonceCount(const std::string &ncHex);

}  // namespace webauth

#endif  // WEB_AUTH_LOGIC_H
