#include "check.h"
#include "util/base64.h"
#include "util/sha256.h"

using namespace phx;

static std::string dec(std::string_view s, bool *ok = nullptr) {
    std::vector<uint8_t> v;
    bool r = base64_decode(s, v);
    if (ok) *ok = r;
    return std::string(v.begin(), v.end());
}

int main() {
    CHECK_EQ(sha256_hex(""), std::string("e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855"));
    CHECK_EQ(sha256_hex("abc"), std::string("ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"));
    CHECK_EQ(sha256_hex("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq"),
             std::string("248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1"));  // two blocks
    CHECK_EQ(sha256_hex("kJQP7kiw5Fk").substr(0, 4), std::string("f1d9"));

    CHECK_EQ(dec("Zm9vYmFy"), std::string("foobar"));
    CHECK_EQ(dec("Zm9vYg=="), std::string("foob"));
    CHECK_EQ(dec("Zm9vYg"), std::string("foob"));     // no padding
    CHECK_EQ(dec("Zm9vYmE"), std::string("fooba"));
    CHECK_EQ(dec(""), std::string());
    CHECK_EQ(dec("-_-_"), dec("+/+/"));               // both alphabets
    bool ok;
    dec("Zm9v!mFy", &ok); CHECK(!ok);
    dec("Z", &ok); CHECK(!ok);
    dec("Zm=vYg", &ok); CHECK(!ok);
    const uint8_t bin[] = {0xfb, 0xff, 0xfe, 0x00};
    CHECK_EQ(base64_encode(bin, 4), std::string("+//+AA=="));
    CHECK_EQ(base64url_encode(bin, 4), std::string("-__-AA"));
    CHECK_EQ(base64url_encode(bin, 4, true), std::string("-__-AA=="));
    CHECK_EQ(base64_encode(nullptr, 0), std::string());

    return check_done();
}
