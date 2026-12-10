#ifndef QCA_WPA2_KEY_WIRE_HPP
#define QCA_WPA2_KEY_WIRE_HPP

#include <stddef.h>
#include <stdint.h>
#include <string.h>

namespace QCAWpa2KeyWire {

constexpr uint32_t kInstallKeyCommand = 0x5009;
constexpr uint32_t kPeerSetParamCommand = 0x6004;
constexpr size_t kInstallKeyCcmpSize = 116;
constexpr size_t kInstallKeyTkipSize = 132;
constexpr size_t kInstallKeySize = kInstallKeyTkipSize;
constexpr size_t kPeerAuthorizationSize = 24;
constexpr size_t kSecurityIndicationSize = 28;

enum class KeyKind { Pairwise, Group };
enum class Cipher : uint32_t { Tkip = 2, Ccmp128 = 4 };

struct SecurityIndication {
    uint16_t peerId;
    KeyKind kind;
    Cipher cipher;
};

namespace detail {

inline void writeLE32(uint8_t *bytes, uint32_t value)
{
    bytes[0] = static_cast<uint8_t>(value);
    bytes[1] = static_cast<uint8_t>(value >> 8);
    bytes[2] = static_cast<uint8_t>(value >> 16);
    bytes[3] = static_cast<uint8_t>(value >> 24);
}

inline void writeTlvHeader(uint8_t *bytes, uint16_t tag, uint16_t size)
{
    writeLE32(bytes, (static_cast<uint32_t>(tag) << 16) | size);
}

inline bool validStationPeer(uint32_t vdev, const uint8_t *bssid)
{
    constexpr uint8_t zeroAddress[6] = {};
    return vdev <= 1 && bssid && !(bssid[0] & 1) &&
           memcmp(bssid, zeroAddress, sizeof(zeroAddress)) != 0;
}

} // namespace detail

// Encode the WMI payload only. QCAWMI adds the WMI command ID and HTC
// transport adds its own header. Supports CCMP-128 (pairwise/group) and TKIP (group).
inline bool encodeInstallKey(uint8_t *out, size_t capacity, uint32_t vdev, const uint8_t *bssid,
                             KeyKind kind, Cipher cipher, uint8_t keyIndex, const uint8_t *keyBytes,
                             size_t &encodedLength, const uint8_t *groupRsc6 = nullptr)
{
    encodedLength = 0;
    constexpr size_t fixedLength = 92;
    constexpr size_t rscLength = 6;
    const uint32_t keyMaterialLen = 16;
    const uint32_t micLen = (cipher == Cipher::Tkip) ? 8 : 0;
    const size_t totalKeyLen = keyMaterialLen + micLen * 2;
    const size_t wireSize = 4 + fixedLength + 4 + totalKeyLen;
    static_assert(kInstallKeyCcmpSize == 4 + fixedLength + 4 + 16, "CCMP install key wire size");
    static_assert(kInstallKeyTkipSize == 4 + fixedLength + 4 + 32, "TKIP install key wire size");

    if (!out || capacity < wireSize || !detail::validStationPeer(vdev, bssid) || !keyBytes)
        return false;
    if (cipher != Cipher::Ccmp128 && cipher != Cipher::Tkip)
        return false;

    const bool group = kind == KeyKind::Group;
    if (group ? (!groupRsc6 || keyIndex < 1 || keyIndex > 3)
              : (kind != KeyKind::Pairwise || cipher != Cipher::Ccmp128 || keyIndex != 0 || groupRsc6))
        return false;

    memset(out, 0, wireSize);
    detail::writeTlvHeader(out, 96, fixedLength);

    uint8_t *fixed = out + 4;
    detail::writeLE32(fixed, vdev);
    memcpy(fixed + 4, bssid, 6);
    detail::writeLE32(fixed + 12, keyIndex);
    detail::writeLE32(fixed + 16, group ? 1U : 0U);
    detail::writeLE32(fixed + 20, static_cast<uint32_t>(cipher));
    if (group)
        memcpy(fixed + 24, groupRsc6, rscLength);
    detail::writeLE32(fixed + 80, keyMaterialLen);
    detail::writeLE32(fixed + 84, micLen);
    detail::writeLE32(fixed + 88, micLen);

    uint8_t *key = fixed + fixedLength;
    detail::writeTlvHeader(key, 17, static_cast<uint16_t>(totalKeyLen));
    memcpy(key + 4, keyBytes, totalKeyLen);
    encodedLength = wireSize;
    return true;
}

inline bool encodeInstallKey(uint8_t *out, size_t capacity, uint32_t vdev, const uint8_t *bssid,
                             KeyKind kind, uint8_t keyIndex, const uint8_t *key16,
                             const uint8_t *groupRsc6 = nullptr)
{
    size_t encodedLength = 0;
    return encodeInstallKey(out, capacity, vdev, bssid, kind, Cipher::Ccmp128, keyIndex, key16,
                            encodedLength, groupRsc6);
}

// Parse an HTC-stripped HTT SECURITY_IND (CCMP-128 pairwise/group, TKIP group).
// The indication carries no VDEV or key index. Callers must match the peer
// against the current mapping and accept only the outstanding key kind and cipher.
inline bool parseSecurityIndication(const uint8_t *data, size_t length, SecurityIndication &out)
{
    if (!data || length != kSecurityIndicationSize || data[0] != 0x0b)
        return false;

    const uint8_t flags = data[1];
    const bool unicast = (flags & 0x80) != 0;
    const uint8_t httCipher = flags & 0x7f;
    Cipher cipher;
    if (httCipher == 6) {
        cipher = Cipher::Ccmp128; // HTT_SECURITY_AES_CCMP
    } else if (httCipher == 4 && !unicast) {
        cipher = Cipher::Tkip;    // HTT_SECURITY_TKIP (group)
    } else {
        return false;
    }

    const auto peer = static_cast<uint16_t>(data[2] | (static_cast<uint16_t>(data[3]) << 8));
    if (peer >= 2048)
        return false;

    out = {peer, unicast ? KeyKind::Pairwise : KeyKind::Group, cipher};
    return true;
}

inline bool encodePeerParam(uint8_t *out, size_t capacity, uint32_t vdev,
                            const uint8_t *bssid, uint32_t paramId, uint32_t value)
{
    if (!out || capacity < kPeerAuthorizationSize || !detail::validStationPeer(vdev, bssid))
        return false;

    memset(out, 0, kPeerAuthorizationSize);
    detail::writeTlvHeader(out, 100, 20);
    detail::writeLE32(out + 4, vdev);
    memcpy(out + 8, bssid, 6);
    detail::writeLE32(out + 16, paramId);
    detail::writeLE32(out + 20, value);
    return true;
}

inline bool encodePeerAuthorization(uint8_t *out, size_t capacity, uint32_t vdev,
                                    const uint8_t *bssid, bool authorized)
{
    return encodePeerParam(out, capacity, vdev, bssid, 3 /* WMI_PEER_AUTHORIZE */,
                           authorized ? 1U : 0U);
}

} // namespace QCAWpa2KeyWire

#endif
