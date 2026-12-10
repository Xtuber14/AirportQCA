#ifndef QCA_EAPOL_M1_HPP
#define QCA_EAPOL_M1_HPP

#include <stddef.h>
#include <stdint.h>
#include <string.h>

namespace QCAEapolM1 {

enum class LinkFormat { NativeWifi, Ethernet };

struct KeyFrameView {
    const uint8_t *bytes;
    size_t length;
};

inline uint16_t readBe16(const uint8_t *p)
{
    return static_cast<uint16_t>((static_cast<uint16_t>(p[0]) << 8) | p[1]);
}

inline bool isUnicast(const uint8_t *address)
{
    static constexpr uint8_t kZeroAddress[6] = {};
    return address && !(address[0] & 1) && memcmp(address, kZeroAddress, 6) != 0;
}

inline bool hasEapolSnap(const uint8_t *p, size_t length)
{
    static constexpr uint8_t kSnap[] = {0xaa, 0xaa, 0x03, 0, 0, 0, 0x88, 0x8e};
    return length >= sizeof(kSnap) && memcmp(p, kSnap, sizeof(kSnap)) == 0;
}

constexpr size_t kFixedKeyLength = 99;

inline size_t keyPacketLength(const uint8_t *packet, size_t available)
{
    if (!packet || available < kFixedKeyLength || packet[0] < 1 || packet[0] > 3 ||
        packet[1] != 3 || packet[4] != 2)
        return 0;
    const size_t wireLength = 4 + readBe16(packet + 2);
    if (wireLength != kFixedKeyLength + readBe16(packet + 97) ||
        wireLength > available || available - wireLength > 3)
        return 0;
    for (size_t i = wireLength; i < available; ++i) {
        if (packet[i] != 0) return 0;
    }
    return wireLength;
}

// Check only the unencrypted WPA2-Personal, CCMP pairwise message 1.
inline bool isKeyMessage1(const uint8_t *p, size_t length)
{
    constexpr size_t kPmkidKdeLength = 22;
    constexpr uint16_t kMessage1KeyInfo = 0x008a; // Version 2, pairwise and ACK.
    const size_t wireLength = keyPacketLength(p, length);
    if (!wireLength || readBe16(p + 5) != kMessage1KeyInfo || readBe16(p + 7) != 16)
        return false;
    const size_t keyDataLength = wireLength - kFixedKeyLength;

    // The eight-byte replay counter is present in the fixed header. There is
    // no stored counter or earlier message to compare in this diagnostic.
    uint8_t nonceBytes = 0;
    for (size_t i = 17; i < 49; ++i) nonceBytes |= p[i];
    if (!nonceBytes) return false;

    static constexpr uint8_t kPmkidKde[] = {221, 20, 0, 0x0f, 0xac, 4};
    return keyDataLength == 0 ||
           (keyDataLength == kPmkidKdeLength &&
            memcmp(p + kFixedKeyLength, kPmkidKde, sizeof(kPmkidKde)) == 0);
}

// Validate the link addresses and EAPOL envelope before a caller compares
// message flags, replay counters, or MICs. The view borrows the RX storage.
inline bool readKeyFrame(const uint8_t *frame, size_t length, LinkFormat format,
                         const uint8_t *station, const uint8_t *bssid, KeyFrameView &out,
                         bool allowProtected = false)
{
    out = {};
    if (!frame || !isUnicast(station) || !isUnicast(bssid) || memcmp(station, bssid, 6) == 0)
        return false;

    size_t offset;
    if (format == LinkFormat::Ethernet) {
        constexpr size_t kEthernetHeaderLength = 14;
        if (length < kEthernetHeaderLength || memcmp(frame, station, 6) != 0 ||
            memcmp(frame + 6, bssid, 6) != 0 || readBe16(frame + 12) != 0x888e)
            return false;
        offset = kEthernetHeaderLength;
    } else if (format == LinkFormat::NativeWifi) {
        constexpr size_t kWifiHeaderLength = 24;
        constexpr size_t kSnapLength = 8;
        if (length < kWifiHeaderLength + kSnapLength) return false;

        // Three-address FromDS data frame, optionally protected after PTK install.
        const uint8_t flagsMask = allowProtected ? 0x87 : 0xc7;
        if ((frame[0] != 0x08 && frame[0] != 0x88) ||
            (frame[1] & flagsMask) != 0x02 || (frame[22] & 0x0f) ||
            memcmp(frame + 4, station, 6) != 0 || memcmp(frame + 10, bssid, 6) != 0 ||
            memcmp(frame + 16, bssid, 6) != 0)
            return false;

        size_t headerLength = kWifiHeaderLength;
        if (frame[0] == 0x88 && !hasEapolSnap(frame + headerLength, length - headerLength)) {
            // Native Wi-Fi may retain QoS in the MSDU, sometimes padded to four bytes.
            if (frame[headerLength] & 0x80) return false; // A-MSDU.
            headerLength += 2;
            if (!hasEapolSnap(frame + headerLength, length - headerLength))
                headerLength += 2;
        }
        // Handle firmware builds that retain an 8-byte CCMP/TKIP IV header on decrypted NativeWifi.
        if (allowProtected && (frame[1] & 0x40) &&
            !hasEapolSnap(frame + headerLength, length - headerLength)) {
            headerLength += 8;
        }

        if (!hasEapolSnap(frame + headerLength, length - headerLength)) return false;
        offset = headerLength + kSnapLength;
    } else {
        return false;
    }

    const uint8_t *packet = frame + offset;
    const size_t wireLength = keyPacketLength(packet, length - offset);
    if (!wireLength) return false;
    out = {packet, wireLength};
    return true;
}

inline bool isMessage1(const uint8_t *frame, size_t length, LinkFormat format,
                       const uint8_t *station, const uint8_t *bssid)
{
    KeyFrameView view;
    return readKeyFrame(frame, length, format, station, bssid, view) &&
        isKeyMessage1(view.bytes, view.length);
}

} // namespace QCAEapolM1

#endif
