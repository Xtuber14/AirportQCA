#include <cassert>
#include <cstdio>
#include <cstring>
#include "QCAWpa2KeyWire.hpp"

using namespace QCAWpa2KeyWire;

namespace {

constexpr uint8_t ap[] = {0x02, 0x11, 0x22, 0x33, 0x44, 0x55};
constexpr uint8_t key[] = {
    0x10, 0x11, 0x12, 0x13, 0x14, 0x15, 0x16, 0x17,
    0x18, 0x19, 0x1a, 0x1b, 0x1c, 0x1d, 0x1e, 0x1f,
};
constexpr uint8_t rsc[] = {0x66, 0x55, 0x44, 0x33, 0x22, 0x11};

void testInstallKey()
{
    constexpr uint8_t pairwise[] = {
        92, 0, 96, 0, 0, 0, 0, 0,                                   // TLV header, VDEV
        0x02, 0x11, 0x22, 0x33, 0x44, 0x55, 0, 0,                   // AP MAC
        0, 0, 0, 0, 0, 0, 0, 0, 4, 0, 0, 0,                        // index, flags, cipher
        0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,            // RSC and global RSC
        0, 0, 0, 0, 0, 0, 0, 0,                                   // TSC
        0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,            // WPI RSC
        0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,            // WPI TSC
        16, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,                       // key and MIC lengths
        16, 0, 17, 0,                                               // byte array TLV
        0x10, 0x11, 0x12, 0x13, 0x14, 0x15, 0x16, 0x17,
        0x18, 0x19, 0x1a, 0x1b, 0x1c, 0x1d, 0x1e, 0x1f,
    };
    static_assert(sizeof(pairwise) == kInstallKeyCcmpSize, "reference pairwise command size");

    uint8_t output[kInstallKeySize + 1];
    memset(output, 0xdd, sizeof(output));
    assert(encodeInstallKey(output, sizeof(output), 0, ap, KeyKind::Pairwise, 0, key));
    assert(memcmp(output, pairwise, sizeof(pairwise)) == 0);
    assert(output[kInstallKeyCcmpSize] == 0xdd);

    uint8_t group[kInstallKeyCcmpSize];
    memcpy(group, pairwise, sizeof(group));
    group[4] = 1;
    group[16] = 3;
    group[20] = 1;
    memcpy(group + 28, rsc, sizeof(rsc));
    memset(output, 0xdd, sizeof(output));
    assert(encodeInstallKey(output, sizeof(output), 1, ap, KeyKind::Group, 3, key, rsc));
    assert(memcmp(output, group, sizeof(group)) == 0);
    assert(output[kInstallKeyCcmpSize] == 0xdd);

    uint8_t tkipKey[32] = {};
    for (size_t i = 0; i < sizeof(tkipKey); ++i) tkipKey[i] = static_cast<uint8_t>(0x30 + i);
    size_t tkipLen = 0;
    memset(output, 0xdd, sizeof(output));
    assert(encodeInstallKey(output, sizeof(output), 1, ap, KeyKind::Group, Cipher::Tkip,
                            2, tkipKey, tkipLen, rsc));
    assert(tkipLen == kInstallKeyTkipSize);
    assert(output[4] == 1 && output[16] == 2 && output[20] == 1 && output[24] == 2);
    assert(memcmp(output + 28, rsc, sizeof(rsc)) == 0);
    assert(output[84] == 16 && output[88] == 8 && output[92] == 8); // key_len=16, txmic=8, rxmic=8
    assert(output[96] == 32 && output[98] == 17);
    assert(memcmp(output + 100, tkipKey, sizeof(tkipKey)) == 0);
    assert(output[kInstallKeyTkipSize] == 0xdd);
}

void testInstallKeyRejectsInvalidInputs()
{
    const uint8_t multicast[] = {1, 1, 2, 3, 4, 5};
    uint8_t out[kInstallKeySize];
    memset(out, 0xdd, sizeof(out));
    assert(!encodeInstallKey(out, kInstallKeyCcmpSize - 1, 0, ap, KeyKind::Pairwise, 0, key));
    assert(!encodeInstallKey(nullptr, sizeof(out), 0, ap, KeyKind::Pairwise, 0, key));
    assert(!encodeInstallKey(out, sizeof(out), 2, ap, KeyKind::Pairwise, 0, key));
    assert(!encodeInstallKey(out, sizeof(out), 0, multicast, KeyKind::Pairwise, 0, key));
    assert(!encodeInstallKey(out, sizeof(out), 0, ap, KeyKind::Pairwise, 0, nullptr));
    assert(!encodeInstallKey(out, sizeof(out), 0, ap, KeyKind::Pairwise, 0, key, rsc));
    assert(!encodeInstallKey(out, sizeof(out), 0, ap, KeyKind::Pairwise, 1, key));
    assert(!encodeInstallKey(out, sizeof(out), 0, ap, KeyKind::Group, 0, key, rsc));
    assert(!encodeInstallKey(out, sizeof(out), 0, ap, KeyKind::Group, 4, key, rsc));
    assert(!encodeInstallKey(out, sizeof(out), 0, ap, KeyKind::Group, 1, key));
    size_t tkipLen = 99;
    assert(!encodeInstallKey(out, sizeof(out), 1, ap, KeyKind::Pairwise, Cipher::Tkip,
                             0, out, tkipLen, nullptr));
    assert(!encodeInstallKey(out, kInstallKeyTkipSize - 1, 1, ap, KeyKind::Group, Cipher::Tkip,
                             1, out, tkipLen, rsc));
    assert(tkipLen == 0);
    for (uint8_t byte : out)
        assert(byte == 0xdd);
}

void testSecurityIndication()
{
    uint8_t indication[kSecurityIndicationSize + 1] = {0x0b, 0x86, 0x23, 0x01};
    SecurityIndication parsed = {};
    assert(parseSecurityIndication(indication, kSecurityIndicationSize, parsed));
    assert(parsed.peerId == 0x123 && parsed.kind == KeyKind::Pairwise && parsed.cipher == Cipher::Ccmp128);

    indication[1] = 0x06;
    indication[2] = 0xff;
    indication[3] = 0x07;
    assert(parseSecurityIndication(indication, kSecurityIndicationSize, parsed));
    assert(parsed.peerId == 0x7ff && parsed.kind == KeyKind::Group && parsed.cipher == Cipher::Ccmp128);

    indication[1] = 0x04;
    indication[2] = 0x10;
    indication[3] = 0x00;
    assert(parseSecurityIndication(indication, kSecurityIndicationSize, parsed));
    assert(parsed.peerId == 0x10 && parsed.kind == KeyKind::Group && parsed.cipher == Cipher::Tkip);

    indication[2] = 0xff;
    indication[3] = 0x07;
    assert(!parseSecurityIndication(indication, kSecurityIndicationSize - 1, parsed));
    assert(!parseSecurityIndication(indication, sizeof(indication), parsed));
    assert(!parseSecurityIndication(nullptr, kSecurityIndicationSize, parsed));

    indication[3] = 0x08;
    assert(!parseSecurityIndication(indication, kSecurityIndicationSize, parsed));
    indication[3] = 0x00;
    indication[1] = 0x80; // Clear, not a CCMP/TKIP install.
    assert(!parseSecurityIndication(indication, kSecurityIndicationSize, parsed));
    indication[1] = 0x84; // Pairwise TKIP disallowed by profile.
    assert(!parseSecurityIndication(indication, kSecurityIndicationSize, parsed));
    indication[0] = 0x0a;
    indication[1] = 0x86;
    assert(!parseSecurityIndication(indication, kSecurityIndicationSize, parsed));
    assert(parsed.peerId == 0x10 && parsed.kind == KeyKind::Group);
}

void testAuthorization()
{
    uint8_t expected[] = {
        20, 0, 100, 0, 1, 0, 0, 0, 0x02, 0x11, 0x22, 0x33,
        0x44, 0x55, 0, 0, 3, 0, 0, 0, 1, 0, 0, 0,
    };
    static_assert(sizeof(expected) == kPeerAuthorizationSize, "authorization command size");
    static_assert(kInstallKeyCommand == 0x5009, "install key command ID");
    static_assert(kPeerSetParamCommand == 0x6004, "peer set param command ID");

    uint8_t out[kPeerAuthorizationSize + 1];
    memset(out, 0xdd, sizeof(out));
    assert(encodePeerAuthorization(out, sizeof(out), 1, ap, true));
    assert(memcmp(out, expected, sizeof(expected)) == 0);
    assert(out[kPeerAuthorizationSize] == 0xdd);

    expected[4] = 0;
    expected[20] = 0;
    assert(encodePeerAuthorization(out, sizeof(out), 0, ap, false));
    assert(memcmp(out, expected, sizeof(expected)) == 0);
    assert(!encodePeerAuthorization(out, kPeerAuthorizationSize - 1, 0, ap, false));
    assert(!encodePeerAuthorization(out, sizeof(out), 2, ap, false));
    assert(memcmp(out, expected, sizeof(expected)) == 0);

    expected[4] = 1;
    expected[16] = 0xff;
    expected[20] = 1;
    assert(encodePeerParam(out, sizeof(out), 1, ap, 0xff, 1));
    assert(memcmp(out, expected, sizeof(expected)) == 0);
}

} // namespace

int main()
{
    testInstallKey();
    testInstallKeyRejectsInvalidInputs();
    testSecurityIndication();
    testAuthorization();
    std::puts("WPA2 CCMP WMI install, HTT acknowledgment, and peer authorization wire tests passed");
}
