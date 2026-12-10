#ifndef QCA_RSN_HPP
#define QCA_RSN_HPP

#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "QCAScanChannels.hpp"

namespace QCARsn {

enum class Status { Missing, Malformed, Unsupported, Selected };

static constexpr uint8_t kElementId = 48;
static constexpr uint8_t kTkip = 2;
static constexpr uint8_t kCcmp128 = 4;
static constexpr uint8_t kPsk = 2;
static constexpr size_t kAssociationIELength = 22;
static constexpr size_t kMaxApIELength = 257;

struct Profile {
    uint8_t groupCipher = 0;
    uint8_t associationIE[kAssociationIELength] = {};
    uint16_t apIELength = 0;
    uint8_t apIE[kMaxApIELength] = {};
};

inline uint16_t readLE16(const uint8_t *bytes)
{
    return static_cast<uint16_t>(bytes[0] | (static_cast<uint16_t>(bytes[1]) << 8));
}

inline bool isSuite(const uint8_t *suite, uint8_t type)
{
    return suite[0] == 0 && suite[1] == 0x0f && suite[2] == 0xac && suite[3] == type;
}

inline bool readSuiteList(const uint8_t *ie, size_t length, size_t &offset,
                          uint8_t supported, bool &found)
{
    if (length - offset < 2) return false;
    const size_t count = readLE16(ie + offset);
    offset += 2;
    if (!count || count > (length - offset) / 4) return false;
    found = false;
    for (size_t i = 0; i < count; ++i, offset += 4) {
        if (isSuite(ie + offset, supported)) found = true;
    }
    return true;
}

inline Status selectWpa2Personal(const uint8_t *ie, size_t length, Profile &out)
{
    out = {};
    if (!length) return Status::Missing;
    // For this profile the group, pairwise and AKM fields must all be explicit.
    if (!ie || length < 20 || length > kMaxApIELength ||
        ie[0] != kElementId || size_t(ie[1]) + 2 != length)
        return Status::Malformed;
    if (readLE16(ie + 2) != 1) return Status::Unsupported;

    const uint8_t group = ie[7];
    const bool groupSupported = (group == kTkip || group == kCcmp128) && isSuite(ie + 4, group);
    size_t offset = 8;
    bool ccmp = false, psk = false;
    if (!readSuiteList(ie, length, offset, kCcmp128, ccmp) ||
        !readSuiteList(ie, length, offset, kPsk, psk))
        return Status::Malformed;

    uint16_t capabilities = 0;
    if (offset < length) {
        if (length - offset < 2) return Status::Malformed;
        capabilities = readLE16(ie + offset);
        offset += 2;
    }
    if (offset < length) {
        if (length - offset < 2) return Status::Malformed;
        const size_t pmkidCount = readLE16(ie + offset);
        offset += 2;
        if (pmkidCount > (length - offset) / 16) return Status::Malformed;
        offset += pmkidCount * 16;
        // An optional Group Management Cipher Suite selector can follow PMKIDs.
        if (length - offset && length - offset != 4) return Status::Malformed;
    }

    const uint16_t pmfRequired = 1u << 6;
    if (!groupSupported || !ccmp || !psk || (capabilities & pmfRequired))
        return Status::Unsupported;

    const uint8_t stationIE[kAssociationIELength] = {
        kElementId, 20, 1, 0, 0, 0x0f, 0xac, group,
        1, 0, 0, 0x0f, 0xac, kCcmp128, 1, 0, 0, 0x0f, 0xac, kPsk, 0, 0
    };
    out.groupCipher = group;
    memcpy(out.associationIE, stationIE, sizeof(stationIE));
    // M3 carries the AP's RSN IE, while M2 carries our selected suite IE.
    out.apIELength = static_cast<uint16_t>(length);
    memcpy(out.apIE, ie, length);
    return Status::Selected;
}

constexpr uint8_t kDsParamElementId = 3;
constexpr uint8_t kHtOperationElementId = 61;

namespace detail {

template <typename Fn>
inline bool walkElements(const uint8_t *ies, size_t length, Fn &&visitor)
{
    if (length && !ies) return false;
    for (size_t offset = 0; offset < length;) {
        if (length - offset < 2) return false;
        const size_t elementLength = size_t(ies[offset + 1]) + 2;
        if (elementLength > length - offset) return false;
        visitor(ies[offset], ies + offset, elementLength);
        offset += elementLength;
    }
    return true;
}

} // namespace detail

inline Status selectWpa2PersonalFromElements(const uint8_t *ies, size_t length, Profile &out)
{
    out = {};
    const uint8_t *rsn = nullptr;
    size_t rsnLength = 0;
    bool duplicateRsn = false;
    const bool valid = detail::walkElements(ies, length, [&](uint8_t id, const uint8_t *elem, size_t elemLen) {
        if (id == kElementId) {
            if (rsn) duplicateRsn = true;
            rsn = elem;
            rsnLength = elemLen;
        }
    });
    if (!valid || duplicateRsn) return Status::Malformed;
    return selectWpa2Personal(rsn, rsnLength, out);
}

inline uint8_t extractChannelFromElements(const uint8_t *ies, size_t length, bool fiveGHz)
{
    uint8_t dsChannel = 0;
    uint8_t htChannel = 0;
    const bool valid = detail::walkElements(ies, length, [&](uint8_t id, const uint8_t *elem, size_t elemLen) {
        if (!fiveGHz && id == kDsParamElementId && elemLen == 3 && !dsChannel) {
            const uint8_t ch = elem[2];
            if (QCAScanChannels::is2GHzChannel(ch)) dsChannel = ch;
        } else if (id == kHtOperationElementId && elemLen >= 3 && !htChannel) {
            const uint8_t ch = elem[2];
            const bool match = fiveGHz ? QCAScanChannels::is5GHzChannel(ch) : QCAScanChannels::is2GHzChannel(ch);
            if (match) htChannel = ch;
        }
    });
    if (!valid) return 0;
    return dsChannel ? dsChannel : htChannel;
}

inline uint8_t extractChannel2GFromElements(const uint8_t *ies, size_t length)
{
    return extractChannelFromElements(ies, length, false);
}

inline uint8_t extractBeaconChannel(const uint8_t *ies, size_t length, uint32_t hintChannel)
{
    const uint8_t ch = extractChannelFromElements(ies, length, hintChannel > 14);
    if (ch || hintChannel) return ch;
    return extractChannelFromElements(ies, length, true);
}

} // namespace QCARsn

#endif
