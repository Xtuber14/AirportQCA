#ifndef QCA_FRAME_CONVERT_HPP
#define QCA_FRAME_CONVERT_HPP

#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "QCAHTTRx.hpp"

namespace QCAFrameConvert {

static constexpr size_t kEthernetHeaderLength = 14;
static constexpr size_t kMaxEthernetFrame = 1600;

namespace detail {

inline uint16_t readBe16(const uint8_t *p)
{
    return static_cast<uint16_t>((static_cast<uint16_t>(p[0]) << 8) | p[1]);
}

inline uint16_t readLe16(const uint8_t *p)
{
    return static_cast<uint16_t>(p[0] | (static_cast<uint16_t>(p[1]) << 8));
}

inline bool isRfc1042Snap(const uint8_t *p, size_t len)
{
    static constexpr uint8_t kPrefix[] = {0xaa, 0xaa, 0x03, 0x00, 0x00, 0x00};
    return len >= 8 && memcmp(p, kPrefix, sizeof(kPrefix)) == 0;
}

template <typename Fn>
inline bool emitFromSnap(const uint8_t *da, const uint8_t *sa, const uint8_t *snapPayload,
                         size_t snapPayloadLen, Fn &&onFrame)
{
    if (!isRfc1042Snap(snapPayload, snapPayloadLen))
        return false;
    const size_t bodyLen = snapPayloadLen - 8;
    const size_t outLen = kEthernetHeaderLength + bodyLen;
    if (outLen > kMaxEthernetFrame)
        return false;

    uint8_t eth[kMaxEthernetFrame];
    memcpy(eth, da, 6);
    memcpy(eth + 6, sa, 6);
    eth[12] = snapPayload[6];
    eth[13] = snapPayload[7];
    if (bodyLen)
        memcpy(eth + kEthernetHeaderLength, snapPayload + 8, bodyLen);
    onFrame(eth, outLen);
    return true;
}

} // namespace detail

inline uint16_t ethernetType(const uint8_t *frame, size_t length)
{
    if (!frame || length < kEthernetHeaderLength)
        return 0;
    return detail::readBe16(frame + 12);
}

template <typename Fn>
inline bool extractEthernetOrSnap(const uint8_t *bytes, size_t length, Fn &&onFrame)
{
    if (length < kEthernetHeaderLength || length > kMaxEthernetFrame)
        return false;
    const uint16_t type = detail::readBe16(bytes + 12);
    if (type >= 0x0600) {
        onFrame(bytes, length);
        return true;
    }
    // 802.3 length-prefixed Ethernet with RFC 1042 SNAP header at +14.
    if (type <= length - kEthernetHeaderLength && type >= 8)
        return detail::emitFromSnap(bytes, bytes + 6, bytes + kEthernetHeaderLength, type, onFrame);
    return false;
}

template <typename Fn>
inline bool extractNativeWifiFrames(const uint8_t *bytes, size_t length, const uint8_t *bssidFilter,
                                    Fn &&onFrame)
{
    if (length < 24)
        return false;

    const uint8_t fc0 = bytes[0];
    const uint8_t fc1 = bytes[1];
    // Only non-null Data frames (type == 2, !(subtype & 4)).
    if ((fc0 & 0x0c) != 0x08 || (fc0 & 0x40) != 0)
        return false;
    // Ignore fragmented MSDUs.
    if ((fc1 & 0x04) || (bytes[22] & 0x0f))
        return false;

    const uint8_t ds = fc1 & 0x03;
    const uint8_t *da = nullptr;
    const uint8_t *sa = nullptr;
    const uint8_t *bssid = nullptr;
    size_t hdrLen = 24;
    if (ds == 0x02) {
        // Infrastructure AP -> STA (FromDS=1, ToDS=0).
        da = bytes + 4;
        bssid = bytes + 10;
        sa = bytes + 16;
    } else if (ds == 0x03) {
        if (length < 30)
            return false;
        hdrLen = 30;
        da = bytes + 4;
        bssid = bytes + 10;
        sa = bytes + 24;
    } else {
        return false;
    }

    if (bssidFilter && memcmp(bssid, bssidFilter, 6) != 0)
        return false;

    bool isAmsdu = false;
    if (fc0 & 0x80) {
        if (length < hdrLen + 2)
            return false;
        const uint16_t qos = detail::readLe16(bytes + hdrLen);
        isAmsdu = (qos & 0x0080) != 0;
        hdrLen += 2;
        if (fc1 & 0x80) {
            if (length < hdrLen + 4)
                return false;
            hdrLen += 4;
        }
    }

    // NativeWifi on QCA6174/QCA9377 may retain 2-byte alignment padding after 26/30-byte
    // MAC headers, and (on some FW builds) an 8-byte CCMP/TKIP IV header when Protected=1.
    const size_t alignedHdr = (hdrLen + 3U) & ~size_t(3U);

    auto tryDirectSnap = [&]() -> bool {
        const size_t candidates[] = {
            hdrLen,
            alignedHdr,
            (fc1 & 0x40) ? hdrLen + 8 : hdrLen,
            (fc1 & 0x40) ? alignedHdr + 8 : alignedHdr,
        };
        for (size_t off : candidates) {
            if (off < length && detail::isRfc1042Snap(bytes + off, length - off)) {
                return detail::emitFromSnap(da, sa, bytes + off, length - off, onFrame);
            }
        }
        return false;
    };

    if (!isAmsdu)
        return tryDirectSnap();

    size_t pos = hdrLen;
    if (alignedHdr < length && alignedHdr != hdrLen) {
        // Subframe length sits at +12 and SNAP at +14 if padding was inserted.
        const size_t unpaddedSnap = pos + kEthernetHeaderLength;
        const size_t paddedSnap = alignedHdr + kEthernetHeaderLength;
        if ((paddedSnap < length && detail::isRfc1042Snap(bytes + paddedSnap, length - paddedSnap)) &&
            !(unpaddedSnap < length && detail::isRfc1042Snap(bytes + unpaddedSnap, length - unpaddedSnap))) {
            pos = alignedHdr;
        }
    }
    if ((fc1 & 0x40) && pos + kEthernetHeaderLength + 8 < length &&
        !detail::isRfc1042Snap(bytes + pos + kEthernetHeaderLength,
                               length - pos - kEthernetHeaderLength) &&
        detail::isRfc1042Snap(bytes + pos + 8 + kEthernetHeaderLength,
                              length - pos - 8 - kEthernetHeaderLength)) {
        pos += 8;
    }

    bool any = false;
    while (pos + kEthernetHeaderLength <= length) {
        const uint8_t *sub = bytes + pos;
        const size_t msduLen = detail::readBe16(sub + 12);
        const size_t subTotal = kEthernetHeaderLength + msduLen;
        if (msduLen < 8 || subTotal > length - pos)
            break;
        if (detail::emitFromSnap(sub, sub + 6, sub + kEthernetHeaderLength, msduLen, onFrame))
            any = true;
        const size_t padded = (subTotal + 3U) & ~size_t(3U);
        if (padded >= length - pos)
            break;
        pos += padded;
    }
    return any || tryDirectSnap();
}

// Convert a validated QCA9377 HTT RX MSDU payload (Ethernet, Dot3Snap, or NativeWifi)
// into one or more canonical Ethernet II frames.
template <typename Fn>
inline bool extractEthernetFrames(const uint8_t *bytes, size_t length, QCAHTTRx::Decap format,
                                  const uint8_t *bssidFilter, Fn &&onFrame,
                                  bool amsduContinuation = false)
{
    if (!bytes || !length)
        return false;

    if (format == QCAHTTRx::Decap::Ethernet || format == QCAHTTRx::Decap::Dot3Snap)
        return extractEthernetOrSnap(bytes, length, onFrame);

    if (format != QCAHTTRx::Decap::NativeWifi)
        return false;

    if (extractNativeWifiFrames(bytes, length, bssidFilter, onFrame))
        return true;

    // A-MSDU continuation descriptors on QCA9377 omit the 802.11 MAC header and start
    // directly with the 802.3 SNAP subframe (or Ethernet II header).
    if (amsduContinuation)
        return extractEthernetOrSnap(bytes, length, onFrame);

    return false;
}

} // namespace QCAFrameConvert

#endif
