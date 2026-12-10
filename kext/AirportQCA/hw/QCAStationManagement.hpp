#ifndef QCA_STATION_MANAGEMENT_HPP
#define QCA_STATION_MANAGEMENT_HPP

#include <stddef.h>
#include <stdint.h>
#include <string.h>

namespace QCAStationManagement {

enum class Reply { None, Authenticated, Associated, Rejected };

static constexpr size_t kHeaderLength = 24;
static constexpr uint8_t kHtCapElementId = 45;
static constexpr size_t kHtCapElementSize = 28;
static constexpr uint8_t kHtOpElementId = 61;
static constexpr uint8_t kVhtCapElementId = 191;
static constexpr size_t kVhtCapElementSize = 14;
static constexpr uint8_t kVhtOpElementId = 192;
static constexpr uint8_t kVendorElementId = 221;
static constexpr uint8_t kWmmInfoElement[] = {
    221, 7, 0x00, 0x50, 0xf2, 0x02, 0x00, 0x01, 0x00
};
static constexpr uint8_t kSupportedRates[] = {
    0x82, 0x84, 0x8b, 0x96, 0x8c, 18, 0x98, 36, 0xb0, 72, 96, 108
};
static constexpr size_t kMainRateCount = 8;
static constexpr size_t kOfdmRateOffset = 4;
static constexpr size_t kOfdmRateCount = sizeof(kSupportedRates) - kOfdmRateOffset;

struct HtWmmApCaps {
    bool hasWmm = false;
    bool hasHt = false;
    bool hasHtOp = false;
    bool hasVht = false;
    bool hasVhtOp = false;
    bool allow40MHz = false;
    int8_t secChanOffset = 0; // 0 = none, 1 = above (HT40+), -1 = below (HT40-)
    uint16_t htCapInfo = 0;
    uint8_t ampduParams = 0;
    uint8_t mcsRxMask[10] = {};
    uint32_t vhtCapInfo = 0;
    uint16_t vhtRxMcsMap = 0xffff;
    uint16_t vhtTxMcsMap = 0xffff;
    uint8_t vhtOpWidth = 0;
    uint8_t vhtCenterSeg0 = 0;
    uint8_t vhtCenterSeg1 = 0;
};

inline uint16_t read16(const uint8_t *field)
{
    return static_cast<uint16_t>(field[0] | (static_cast<uint16_t>(field[1]) << 8));
}

inline void write16(uint8_t *field, uint16_t value)
{
    field[0] = static_cast<uint8_t>(value);
    field[1] = static_cast<uint8_t>(value >> 8);
}

inline uint32_t read32(const uint8_t *field)
{
    return static_cast<uint32_t>(field[0]) |
           (static_cast<uint32_t>(field[1]) << 8) |
           (static_cast<uint32_t>(field[2]) << 16) |
           (static_cast<uint32_t>(field[3]) << 24);
}

inline void write32(uint8_t *field, uint32_t value)
{
    field[0] = static_cast<uint8_t>(value);
    field[1] = static_cast<uint8_t>(value >> 8);
    field[2] = static_cast<uint8_t>(value >> 16);
    field[3] = static_cast<uint8_t>(value >> 24);
}

inline bool unicastAddress(const uint8_t *address)
{
    static constexpr uint8_t kZero[6] = {};
    return address && !(address[0] & 1) && memcmp(address, kZero, sizeof(kZero)) != 0;
}

inline bool stationAddresses(const uint8_t *local, const uint8_t *bssid)
{
    return unicastAddress(local) && unicastAddress(bssid) && memcmp(local, bssid, 6) != 0;
}

inline void buildHeader(uint8_t *out, uint8_t subtype, const uint8_t *local,
                        const uint8_t *bssid, uint16_t sequence)
{
    memset(out, 0, kHeaderLength);
    out[0] = subtype;
    memcpy(out + 4, bssid, 6);
    memcpy(out + 10, local, 6);
    memcpy(out + 16, bssid, 6);
    write16(out + 22, static_cast<uint16_t>((sequence & 0x0fff) << 4));
}

inline size_t buildAuthentication(uint8_t *out, size_t capacity, const uint8_t *local,
                                  const uint8_t *bssid, uint16_t sequence)
{
    static constexpr size_t kLength = kHeaderLength + 6;
    if (!out || capacity < kLength || !stationAddresses(local, bssid)) return 0;

    buildHeader(out, 0xb0, local, bssid, sequence);
    write16(out + kHeaderLength, 0); // Open System authentication
    write16(out + kHeaderLength + 2, 1);
    write16(out + kHeaderLength + 4, 0);
    return kLength;
}

inline size_t buildHtCapabilities(uint8_t *out, size_t capacity, uint16_t capInfo,
                                  uint8_t ampduParams = 0x1b, uint8_t mcsMask0 = 0xff)
{
    if (!out || capacity < kHtCapElementSize || !capInfo) return 0;
    memset(out, 0, kHtCapElementSize);
    out[0] = kHtCapElementId;
    out[1] = static_cast<uint8_t>(kHtCapElementSize - 2);
    write16(out + 2, capInfo);
    out[4] = ampduParams;
    out[5] = mcsMask0;
    out[17] = 0x01; // tx_params: TX MCS Set Defined
    return kHtCapElementSize;
}

inline size_t buildVhtCapabilities(uint8_t *out, size_t capacity, uint32_t vhtCapInfo,
                                   uint16_t mcsMap = 0xfffe)
{
    if (!out || capacity < kVhtCapElementSize || !vhtCapInfo) return 0;
    memset(out, 0, kVhtCapElementSize);
    out[0] = kVhtCapElementId;
    out[1] = static_cast<uint8_t>(kVhtCapElementSize - 2);
    write32(out + 2, vhtCapInfo);
    write16(out + 6, mcsMap);
    write16(out + 8, 0);
    write16(out + 10, mcsMap);
    write16(out + 12, 0);
    return kVhtCapElementSize;
}

inline size_t buildAssociation(uint8_t *out, size_t capacity, const uint8_t *local,
                               const uint8_t *bssid, uint16_t sequence, const uint8_t *ssid,
                               size_t ssidLength, const uint8_t *rsn, size_t rsnLength,
                               const uint8_t *htCap = nullptr, size_t htCapLength = 0,
                               bool includeWmm = false, bool fiveGHz = false,
                               const uint8_t *vhtCap = nullptr, size_t vhtCapLength = 0)
{
    if (!out || !stationAddresses(local, bssid) || !ssid || !ssidLength || ssidLength > 32)
        return 0;
    if (rsnLength && (!rsn || rsnLength < 20 || rsnLength > 257 || rsn[0] != 48 ||
                      static_cast<size_t>(rsn[1]) + 2 != rsnLength || read16(rsn + 2) != 1))
        return 0;
    if (htCapLength && (!htCap || htCapLength != kHtCapElementSize ||
                        htCap[0] != kHtCapElementId || htCap[1] != kHtCapElementSize - 2))
        return 0;
    if (vhtCapLength && (!vhtCap || vhtCapLength != kVhtCapElementSize ||
                         vhtCap[0] != kVhtCapElementId || vhtCap[1] != kVhtCapElementSize - 2))
        return 0;

    const size_t ratesElementBytes = fiveGHz ? (2 + kOfdmRateCount) : (4 + sizeof(kSupportedRates));
    const size_t wmmLength = includeWmm ? sizeof(kWmmInfoElement) : 0;
    const size_t length = kHeaderLength + 4 + 2 + ssidLength +
        ratesElementBytes + rsnLength + htCapLength + vhtCapLength + wmmLength;
    if (capacity < length) return 0;

    buildHeader(out, 0, local, bssid, sequence);
    const uint16_t capabilities = (fiveGHz ? 0x0001U : 0x0421U) | (rsnLength ? 0x0010U : 0U);
    write16(out + kHeaderLength, capabilities);
    write16(out + kHeaderLength + 2, 1);
    size_t offset = kHeaderLength + 4;
    out[offset++] = 0; // SSID IE
    out[offset++] = static_cast<uint8_t>(ssidLength);
    memcpy(out + offset, ssid, ssidLength);
    offset += ssidLength;

    if (fiveGHz) {
        // 5 GHz omits CCK rates and Tag 50; OFDM 6..54 fits inside Tag 1.
        out[offset++] = 1;
        out[offset++] = static_cast<uint8_t>(kOfdmRateCount);
        memcpy(out + offset, kSupportedRates + kOfdmRateOffset, kOfdmRateCount);
        offset += kOfdmRateCount;
    } else {
        out[offset++] = 1;
        out[offset++] = kMainRateCount;
        memcpy(out + offset, kSupportedRates, kMainRateCount);
        offset += kMainRateCount;
        const size_t extraRates = sizeof(kSupportedRates) - kMainRateCount;
        out[offset++] = 50;
        out[offset++] = static_cast<uint8_t>(extraRates);
        memcpy(out + offset, kSupportedRates + kMainRateCount, extraRates);
        offset += extraRates;
    }
    if (rsnLength) {
        memcpy(out + offset, rsn, rsnLength);
        offset += rsnLength;
    }
    if (htCapLength) {
        memcpy(out + offset, htCap, htCapLength);
        offset += htCapLength;
    }
    if (vhtCapLength) {
        memcpy(out + offset, vhtCap, vhtCapLength);
        offset += vhtCapLength;
    }
    if (wmmLength) {
        memcpy(out + offset, kWmmInfoElement, wmmLength);
        offset += wmmLength;
    }
    return length;
}

inline bool validTrailingElements(const uint8_t *frame, size_t offset, size_t length)
{
    while (offset < length) {
        if (length - offset < 2 || frame[offset + 1] > length - offset - 2) return false;
        offset += 2 + frame[offset + 1];
    }
    return true;
}

inline bool extractHtWmmCaps(const uint8_t *ies, size_t length, HtWmmApCaps &out)
{
    out = {};
    if (!length) return true;
    if (!ies || !validTrailingElements(ies, 0, length)) return false;

    static constexpr uint8_t kWmmPrefix[] = {0x00, 0x50, 0xf2, 0x02};
    for (size_t offset = 0; offset < length; offset += 2 + ies[offset + 1]) {
        const uint8_t tag = ies[offset];
        const uint8_t size = ies[offset + 1];
        const uint8_t *payload = ies + offset + 2;
        if (tag == kHtCapElementId && size == kHtCapElementSize - 2) {
            out.hasHt = true;
            out.htCapInfo = read16(payload);
            out.ampduParams = payload[2];
            memcpy(out.mcsRxMask, payload + 3, sizeof(out.mcsRxMask));
        } else if (tag == kHtOpElementId && size >= 2) {
            out.hasHtOp = true;
            const uint8_t sec = payload[1] & 0x03U;
            out.allow40MHz = ((payload[1] & 0x04U) != 0) && (sec == 1U || sec == 3U);
            out.secChanOffset = (sec == 1U) ? 1 : ((sec == 3U) ? -1 : 0);
        } else if (tag == kVhtCapElementId && size == kVhtCapElementSize - 2) {
            out.hasVht = true;
            out.vhtCapInfo = read32(payload);
            out.vhtRxMcsMap = read16(payload + 4);
            out.vhtTxMcsMap = read16(payload + 8);
        } else if (tag == kVhtOpElementId && size >= 3) {
            out.hasVhtOp = true;
            out.vhtOpWidth = payload[0];
            out.vhtCenterSeg0 = payload[1];
            out.vhtCenterSeg1 = payload[2];
        } else if (tag == kVendorElementId && size >= 6 &&
                   memcmp(payload, kWmmPrefix, sizeof(kWmmPrefix)) == 0 &&
                   (payload[4] == 0x00 || payload[4] == 0x01) &&
                   payload[5] == 0x01) {
            out.hasWmm = true;
        }
    }
    return true;
}

struct LegacyRates {
    uint8_t count = 0;
    uint8_t rates[sizeof(kSupportedRates)] = {};
};

inline bool selectLegacyRates(const uint8_t *ies, size_t length, LegacyRates &out,
                              bool fiveGHz = false)
{
    out = {};
    if (!ies || !validTrailingElements(ies, 0, length)) return false;
    const size_t minIndex = fiveGHz ? kOfdmRateOffset : 0;
    uint16_t selected = 0;
    for (size_t offset = 0; offset < length; offset += 2 + ies[offset + 1]) {
        const uint8_t tag = ies[offset], size = ies[offset + 1];
        if (tag != 1 && tag != 50) continue;
        if (!size || (tag == 1 && size > kMainRateCount)) return false;
        for (size_t j = 0; j < size; ++j) {
            const uint8_t advertised = ies[offset + 2 + j];
            size_t index = minIndex;
            while (index < sizeof(kSupportedRates) &&
                   (kSupportedRates[index] & 0x7f) != (advertised & 0x7f)) ++index;
            if (index < sizeof(kSupportedRates)) selected |= static_cast<uint16_t>(1U << index);
            else if (advertised & 0x80) return false;
        }
    }
    for (size_t i = minIndex; i < sizeof(kSupportedRates); ++i) {
        if (selected & (1U << i)) {
            // The firmware rate code marks CCK, independently of the AP's
            // 802.11 Basic bit. The first four supported rates are CCK.
            out.rates[out.count++] = (kSupportedRates[i] & 0x7f) | (i < 4 ? 0x80 : 0);
        }
    }
    return out.count != 0;
}

inline Reply readReply(const uint8_t *frame, size_t length, const uint8_t *local,
                       const uint8_t *bssid, bool awaitingAssociation,
                       uint16_t &status, uint16_t &aid)
{
    status = 0;
    aid = 0;
    if (!frame || length < kHeaderLength + 6 || !stationAddresses(local, bssid))
        return Reply::None;

    const uint16_t control = read16(frame);
    const uint16_t expected = awaitingAssociation ? 0x10 : 0xb0;
    // Disallow non-management, fragmented, protected, and extended-header frames.
    if ((control & 0xc70f) || (control & 0x00f0) != expected || (read16(frame + 22) & 0xf) ||
        memcmp(frame + 4, local, 6) != 0 || memcmp(frame + 10, bssid, 6) != 0 ||
        memcmp(frame + 16, bssid, 6) != 0 ||
        !validTrailingElements(frame, kHeaderLength + 6, length))
        return Reply::None;

    if (!awaitingAssociation) {
        if (read16(frame + kHeaderLength) != 0 || read16(frame + kHeaderLength + 2) != 2)
            return Reply::None;
        status = read16(frame + kHeaderLength + 4);
        return status ? Reply::Rejected : Reply::Authenticated;
    }

    status = read16(frame + kHeaderLength + 2);
    if (status) return Reply::Rejected;
    const uint16_t assigned = read16(frame + kHeaderLength + 4) & 0x3fff;
    if (!assigned || assigned > 2007) return Reply::None;
    aid = assigned;
    return Reply::Associated;
}

} // namespace QCAStationManagement

#endif
