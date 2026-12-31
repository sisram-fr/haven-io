// haven-io: tests of the rules that protect the board (security notes of the 2026 review):
// web requests and uploads, Digest login (nonce, counter, path), setup network.
#include <unity.h>
#include <string>

#include "../../src/network/web_auth_logic.cpp"
#include "../../src/network/fallback_settings.h"

using webauth::DigestNonces;
using webauth::RequestFacts;
using webauth::Verdict;

namespace {
RequestFacts homeRequest(const char *url, bool changes = false) {
    RequestFacts f;
    f.url = url;
    f.changes = changes;
    f.hostLocal = true;
    f.requestHeader = true;
    return f;
}
}  // namespace

void test_auth_local_host_names() {
    TEST_ASSERT_TRUE(webauth::isLocalHost("192.168.1.43"));
    TEST_ASSERT_TRUE(webauth::isLocalHost("Haven-io.local:80"));
    TEST_ASSERT_TRUE(webauth::isLocalHost("haven-io"));
    TEST_ASSERT_TRUE(webauth::isLocalHost("box.home.arpa"));
    TEST_ASSERT_FALSE(webauth::isLocalHost("attacker.example.com"));
    TEST_ASSERT_FALSE(webauth::isLocalHost("192.168.1.999.example.com"));
    TEST_ASSERT_FALSE(webauth::isLocalHost(""));
    TEST_ASSERT_EQUAL_STRING("haven-io.local", webauth::hostWithoutPort("HAVEN-IO.local:8080").c_str());
}

void test_auth_home_network_rules() {
    TEST_ASSERT_TRUE(webauth::check(homeRequest("/api/devices")) == Verdict::Allow);
    TEST_ASSERT_TRUE(webauth::check(homeRequest("/a/../1W.json")) == Verdict::BadPath);
    auto f = homeRequest("/api/devices");
    f.hostLocal = false;  // DNS rebinding
    TEST_ASSERT_TRUE(webauth::check(f) == Verdict::UnknownHost);
    f = homeRequest("/api/command", true);
    f.requestHeader = false;  // another site's page
    TEST_ASSERT_TRUE(webauth::check(f) == Verdict::MissingHeader);
    f = homeRequest("/ws");
    f.sameOrigin = false;
    TEST_ASSERT_TRUE(webauth::check(f) == Verdict::Forbidden);
    // password set: needed everywhere, except the guest page
    f = homeRequest("/index.html");
    f.passwordSet = true;
    TEST_ASSERT_TRUE(webauth::needsPassword(f));
    TEST_ASSERT_TRUE(webauth::check(f) == Verdict::NeedPassword);
    f.passwordOk = true;
    TEST_ASSERT_TRUE(webauth::check(f) == Verdict::Allow);
    f = homeRequest("/guest.html");
    f.passwordSet = true;
    f.guest = true;
    TEST_ASSERT_FALSE(webauth::needsPassword(f));
}

// S1: an upload is judged by the same rules as the request it belongs to.
void test_auth_uploads() {
    auto f = homeRequest("/api/filesystem", true);
    f.passwordSet = true;
    TEST_ASSERT_TRUE(webauth::check(f) == Verdict::NeedPassword);  // no login: nothing written
    f.passwordOk = true;
    f.requestHeader = false;
    TEST_ASSERT_TRUE(webauth::check(f) == Verdict::MissingHeader);  // another site's page
    f.setupPortal = true;
    f.requestHeader = true;
    TEST_ASSERT_TRUE(webauth::check(f) == Verdict::Forbidden);  // never from the setup network
}

// S2: on the setup network, the Wi-Fi API asks for the web password once it is set.
void test_auth_setup_network() {
    RequestFacts f;
    f.setupPortal = true;
    f.url = "/api/wifi";
    f.changes = true;
    f.requestHeader = true;
    TEST_ASSERT_TRUE(webauth::check(f) == Verdict::Allow);  // first installation: no password yet
    f.passwordSet = true;
    TEST_ASSERT_TRUE(webauth::check(f) == Verdict::NeedPassword);
    f.passwordOk = true;
    TEST_ASSERT_TRUE(webauth::check(f) == Verdict::Allow);
    f.passwordOk = false;
    f.url = "/setup.html";
    f.changes = false;
    TEST_ASSERT_TRUE(webauth::check(f) == Verdict::Allow);  // the page itself stays open
    f.url = "/api/info";
    TEST_ASSERT_TRUE(webauth::check(f) == Verdict::Allow);
    f.url = "/api/command";
    TEST_ASSERT_TRUE(webauth::check(f) == Verdict::Forbidden);
    TEST_ASSERT_FALSE(webauth::isSetupPortalPathAllowed("/a/../../1W.json"));
    TEST_ASSERT_TRUE(webauth::isSetupPortalPathAllowed("/a/index.js"));
}

void test_auth_digest_header() {
    webauth::DigestFields d;
    TEST_ASSERT_TRUE(webauth::parseDigestHeader(
        "Digest username=\"admin\", realm=\"haven-io\", nonce=\"abc\", uri=\"/api/logs?since=5\", "
        "algorithm=MD5, response=\"0123\", qop=auth, nc=0000000a, cnonce=\"xyz\"", d));
    TEST_ASSERT_EQUAL_STRING("admin", d.username.c_str());
    TEST_ASSERT_EQUAL_STRING("/api/logs?since=5", d.uri.c_str());
    TEST_ASSERT_EQUAL_STRING("0000000a", d.nc.c_str());
    TEST_ASSERT_TRUE(webauth::digestUriMatches(d.uri, "/api/logs"));
    TEST_ASSERT_FALSE(webauth::digestUriMatches(d.uri, "/api/security"));  // signed for another path
    // Basic, or Digest without qop/nc: refused
    TEST_ASSERT_FALSE(webauth::parseDigestHeader("Basic YWRtaW46cGFzcw==", d));
    TEST_ASSERT_FALSE(webauth::parseDigestHeader("Digest username=\"admin\", nonce=\"abc\", uri=\"/\", response=\"1\"", d));
    TEST_ASSERT_EQUAL_UINT32(10, webauth::parseNonceCount("0000000a"));
    TEST_ASSERT_EQUAL_UINT32(0, webauth::parseNonceCount("zz"));
    TEST_ASSERT_EQUAL_UINT32(0, webauth::parseNonceCount("123456789"));
}

// S3: a captured request cannot be sent again.
void test_auth_digest_replay() {
    DigestNonces nonces;
    TEST_ASSERT_TRUE(nonces.use("unknown", "00000001", 0) == DigestNonces::Result::Stale);
    nonces.issue("n1", 1000);
    TEST_ASSERT_TRUE(nonces.peek("n1", "00000001", 1000) == DigestNonces::Result::Ok);
    TEST_ASSERT_TRUE(nonces.peek("n1", "00000001", 1000) == DigestNonces::Result::Ok);  // peek keeps nothing
    TEST_ASSERT_TRUE(nonces.use("n1", "00000001", 1000) == DigestNonces::Result::Ok);
    TEST_ASSERT_TRUE(nonces.use("n1", "00000001", 1000) == DigestNonces::Result::Replayed);
    TEST_ASSERT_TRUE(nonces.peek("n1", "00000001", 1000) == DigestNonces::Result::Replayed);
    // counters out of order (parallel requests): each one once
    TEST_ASSERT_TRUE(nonces.use("n1", "00000003", 1000) == DigestNonces::Result::Ok);
    TEST_ASSERT_TRUE(nonces.use("n1", "00000002", 1000) == DigestNonces::Result::Ok);
    TEST_ASSERT_TRUE(nonces.use("n1", "00000002", 1000) == DigestNonces::Result::Replayed);
    TEST_ASSERT_TRUE(nonces.use("n1", "00000000", 1000) == DigestNonces::Result::Replayed);
    // far behind the highest counter: refused
    TEST_ASSERT_TRUE(nonces.use("n1", "00000100", 1000) == DigestNonces::Result::Ok);
    TEST_ASSERT_TRUE(nonces.use("n1", "00000004", 1000) == DigestNonces::Result::Replayed);
    // too old: the browser gets a new nonce
    TEST_ASSERT_TRUE(nonces.use("n1", "00000101", 1000 + DigestNonces::LIFETIME_MS) == DigestNonces::Result::Stale);
    // the oldest nonce is forgotten when all slots are used
    for (int i = 0; i < DigestNonces::SLOTS; ++i) nonces.issue("x" + std::to_string(i), 2000);
    TEST_ASSERT_TRUE(nonces.peek("n1", "00000200", 2000) == DigestNonces::Result::Stale);
    TEST_ASSERT_TRUE(nonces.peek("x0", "00000001", 2000) == DigestNonces::Result::Ok);
}

// F5g: fallback network settings within their range.
void test_fallback_settings_range() {
    TEST_ASSERT_EQUAL_UINT16(1, clampFallbackRetries(0));  // 0 opened the setup network at every start
    TEST_ASSERT_EQUAL_UINT16(3, clampFallbackRetries(3));
    TEST_ASSERT_EQUAL_UINT16(20, clampFallbackRetries(70000));
    TEST_ASSERT_EQUAL_UINT16(30, clampFallbackTimeout(-5));
    TEST_ASSERT_EQUAL_UINT16(600, clampFallbackTimeout(600));
    TEST_ASSERT_EQUAL_UINT16(3600, clampFallbackTimeout(100000));
}

void run_security_tests() {
    RUN_TEST(test_auth_local_host_names);
    RUN_TEST(test_auth_home_network_rules);
    RUN_TEST(test_auth_uploads);
    RUN_TEST(test_auth_setup_network);
    RUN_TEST(test_auth_digest_header);
    RUN_TEST(test_auth_digest_replay);
    RUN_TEST(test_fallback_settings_range);
}
