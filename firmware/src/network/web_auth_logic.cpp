// haven-io: rules that protect the web interface and API (see web_auth_logic.h).
#include "network/web_auth_logic.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>

namespace webauth {

namespace {
bool startsWith(const std::string &text, const char *prefix) {
    return text.rfind(prefix, 0) == 0;
}

bool endsWith(const std::string &text, const std::string &suffix) {
    return text.size() >= suffix.size() &&
           text.compare(text.size() - suffix.size(), suffix.size(), suffix) == 0;
}

// "192.168.1.14": four numbers from 0 to 255.
bool isIpv4(const std::string &host) {
    int parts = 0;
    size_t i = 0;
    while (i <= host.size()) {
        size_t end = host.find('.', i);
        if (end == std::string::npos) end = host.size();
        const std::string part = host.substr(i, end - i);
        if (part.empty() || part.size() > 3 ||
            !std::all_of(part.begin(), part.end(), [](unsigned char c) { return std::isdigit(c); }) ||
            std::strtol(part.c_str(), nullptr, 10) > 255) {
            return false;
        }
        ++parts;
        i = end + 1;
    }
    return parts == 4;
}

bool isApi(const std::string &url) { return startsWith(url, "/api/"); }
}  // namespace

std::string hostWithoutPort(const std::string &host) {
    std::string name = host.substr(0, host.find(':'));
    std::transform(name.begin(), name.end(), name.begin(), [](unsigned char c) { return std::tolower(c); });
    return name;
}

bool isLocalHost(const std::string &hostHeader) {
    const std::string host = hostWithoutPort(hostHeader);
    if (host.empty()) return false;
    if (isIpv4(host) || host.find('.') == std::string::npos) return true;
    static const char *const localSuffixes[] = {".local", ".lan", ".home", ".home.arpa", ".internal", ".localdomain"};
    return std::any_of(std::begin(localSuffixes), std::end(localSuffixes),
                       [&](const char *suffix) { return endsWith(host, suffix); });
}

bool isSetupPortalPathAllowed(const std::string &url) {
    // "..": "/a/../../1W.json" would open the device keys on this open network.
    if (url.find("..") != std::string::npos) return false;
    // "/a/": interface files (scripts, style, font), shared with the main page.
    return url == "/setup.html" || startsWith(url, "/a/") ||
           url == "/api/wifi" || url == "/api/wifi-scan" ||
           url == "/api/network" || url == "/api/info";
}

bool needsPassword(const RequestFacts &facts) {
    if (!facts.passwordSet) return false;
    // Setup network: the page and the board's name stay open (the browser shows the setup
    // page, then asks for the password when the Wi-Fi settings are read or changed).
    if (facts.setupPortal) return isApi(facts.url) && facts.url != "/api/info";
    return !facts.guest;
}

Verdict check(const RequestFacts &facts) {
    // A path that goes up a folder could read any file of the board (device keys).
    if (facts.url.find("..") != std::string::npos) return Verdict::BadPath;
    const bool api = isApi(facts.url);
    const bool ws = facts.url == "/ws";
    if (facts.setupPortal) {
        if (!isSetupPortalPathAllowed(facts.url)) return Verdict::Forbidden;
    } else if ((api || ws) && !facts.hostLocal) {
        return Verdict::UnknownHost;
    }
    if (needsPassword(facts) && !facts.passwordOk) return Verdict::NeedPassword;
    if (api && facts.changes && !facts.requestHeader) return Verdict::MissingHeader;
    if (ws && !facts.sameOrigin) return Verdict::Forbidden;
    return Verdict::Allow;
}

bool parseDigestHeader(const std::string &header, DigestFields &out) {
    if (header.size() < 7 || !std::equal(header.begin(), header.begin() + 7, "digest ",
                                         [](char a, char b) { return std::tolower(static_cast<unsigned char>(a)) == b; })) {
        return false;
    }
    out = DigestFields{};
    size_t i = 7;
    while (i < header.size()) {
        while (i < header.size() && (header[i] == ' ' || header[i] == ',')) ++i;
        const size_t eq = header.find('=', i);
        if (eq == std::string::npos) break;
        const std::string name = header.substr(i, eq - i);
        std::string value;
        i = eq + 1;
        if (i < header.size() && header[i] == '"') {
            const size_t close = header.find('"', i + 1);
            if (close == std::string::npos) return false;
            value = header.substr(i + 1, close - i - 1);
            i = close + 1;
        } else {
            const size_t comma = header.find(',', i);
            value = header.substr(i, comma == std::string::npos ? std::string::npos : comma - i);
            i = comma == std::string::npos ? header.size() : comma;
        }
        if (name == "username") out.username = value;
        else if (name == "realm") out.realm = value;
        else if (name == "nonce") out.nonce = value;
        else if (name == "uri") out.uri = value;
        else if (name == "response") out.response = value;
        else if (name == "qop") out.qop = value;
        else if (name == "nc") out.nc = value;
        else if (name == "cnonce") out.cnonce = value;
    }
    return !out.nonce.empty() && !out.uri.empty() && !out.response.empty() &&
           out.qop == "auth" && parseNonceCount(out.nc) != 0 && !out.cnonce.empty();
}

bool digestUriMatches(const std::string &signedUri, const std::string &path) {
    return signedUri.substr(0, signedUri.find('?')) == path;
}

uint32_t parseNonceCount(const std::string &ncHex) {
    if (ncHex.empty() || ncHex.size() > 8 ||
        !std::all_of(ncHex.begin(), ncHex.end(), [](unsigned char c) { return std::isxdigit(c); })) {
        return 0;
    }
    return static_cast<uint32_t>(std::strtoul(ncHex.c_str(), nullptr, 16));
}

void DigestNonces::issue(const std::string &nonce, uint32_t nowMs) {
    slots_[next_] = Slot{nonce, nowMs, 0, 0};
    next_ = (next_ + 1) % SLOTS;
}

int DigestNonces::find(const std::string &nonce, uint32_t nowMs) const {
    for (int i = 0; i < SLOTS; ++i) {
        const Slot &slot = slots_[i];
        if (!slot.nonce.empty() && slot.nonce == nonce && nowMs - slot.issuedMs < LIFETIME_MS) return i;
    }
    return -1;
}

DigestNonces::Result DigestNonces::checkCounter(const Slot &slot, uint32_t nc) {
    if (nc == 0) return Result::Replayed;
    if (nc > slot.highest) return Result::Ok;
    const uint32_t behind = slot.highest - nc;
    if (behind >= WINDOW) return Result::Replayed;
    return (slot.seen >> behind) & 1u ? Result::Replayed : Result::Ok;
}

DigestNonces::Result DigestNonces::peek(const std::string &nonce, const std::string &ncHex, uint32_t nowMs) const {
    const int i = find(nonce, nowMs);
    if (i < 0) return Result::Stale;
    return checkCounter(slots_[i], parseNonceCount(ncHex));
}

DigestNonces::Result DigestNonces::use(const std::string &nonce, const std::string &ncHex, uint32_t nowMs) {
    const int i = find(nonce, nowMs);
    if (i < 0) return Result::Stale;
    Slot &slot = slots_[i];
    const uint32_t nc = parseNonceCount(ncHex);
    const Result result = checkCounter(slot, nc);
    if (result != Result::Ok) return result;
    if (nc > slot.highest) {
        const uint32_t shift = nc - slot.highest;
        slot.seen = shift >= WINDOW ? 0 : slot.seen << shift;
        slot.highest = nc;
        slot.seen |= 1u;
    } else {
        slot.seen |= uint64_t{1} << (slot.highest - nc);
    }
    return Result::Ok;
}

}  // namespace webauth
