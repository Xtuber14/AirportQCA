#ifndef QCA_HTT_RX_HPP
#define QCA_HTT_RX_HPP

#include <stddef.h>
#include <stdint.h>

namespace QCAHTTRx {

constexpr uint8_t kInOrderAddressIndication = 0x12;
constexpr uint16_t kRingSize = 2048;
constexpr size_t kBufferSize = 2048;
constexpr uint16_t kFillLevel = (kRingSize / 2) - 1;
constexpr size_t kPoolSize = kRingSize * kBufferSize;
constexpr size_t kInOrderHeaderSize = 8;
constexpr size_t kInOrderEntrySize = 8;
constexpr size_t kAttentionOffset = 4;
constexpr uint8_t kOffloadFlag = 1U << 5;
#if QCA_NATIVE_JOIN_TEST
constexpr uint8_t kFragmentFlag = 1U << 6;
constexpr size_t kPayloadOffset = 300;
#endif

constexpr uint16_t nextIndex(uint16_t index)
{
    return (index + 1) & (kRingSize - 1);
}

inline bool descriptorComplete(const uint8_t *buffer)
{
    // RX_ATTENTION_FLAGS_MSDU_DONE is bit 31 of the little-endian word.
    return (buffer[kAttentionOffset + 3] & 0x80) != 0;
}

#if QCA_NATIVE_JOIN_TEST
enum class Decap : uint8_t { NativeWifi = 1, Ethernet = 2, Dot3Snap = 3 };

enum class DropReason : uint8_t {
    None = 0,
    FwDiscard,
    Incomplete,
    Attention,
    FragInfo,
    Continuation,
    BadFormat
};

struct Payload {
    const uint8_t *bytes;
    uint16_t length;
    uint16_t peer;
    uint8_t vdev;
    Decap format;
    bool encrypted;
    bool isFirstMsdu;
    bool isLastMsdu;
};

inline uint16_t read16(const uint8_t *bytes)
{
    return static_cast<uint16_t>(bytes[0] | (static_cast<uint16_t>(bytes[1]) << 8));
}

inline uint32_t read32(const uint8_t *bytes)
{
    return read16(bytes) | (static_cast<uint32_t>(read16(bytes + 2)) << 16);
}

inline bool inspectInOrderMsdu(const uint8_t *indication, const uint8_t *entry,
                               const uint8_t *buffer, Payload &out, bool allowAmsdu,
                               DropReason &dropReason, uint32_t &badWord)
{
    dropReason = DropReason::None;
    badWord = 0;
    const uint8_t info = indication[1];
    if ((info & kFragmentFlag) || (entry[6] & 1)) {
        dropReason = DropReason::FwDiscard;
        badWord = static_cast<uint32_t>(info) | (static_cast<uint32_t>(entry[6]) << 8);
        return false; // FW_RX_DESC_DISCARD.
    }
    const uint16_t peer = read16(indication + 2);
    const uint8_t vdev = indication[4];

    if (info & kOffloadFlag) {
        constexpr size_t kOffloadHeader = 7;
        const uint16_t length = read16(buffer);
        if (!length || length > kBufferSize - kOffloadHeader || read16(buffer + 2) != peer ||
            buffer[4] != vdev || (buffer[6] & 1)) {
            dropReason = DropReason::BadFormat;
            badWord = length;
            return false;
        }
        out = {buffer + kOffloadHeader, length, peer, vdev, Decap::NativeWifi, false, true, true};
        return true;
    }

    if (!descriptorComplete(buffer)) {
        dropReason = DropReason::Incomplete;
        return false;
    }

    constexpr uint32_t kBadAttention = (1U << 3) | (1U << 4) | (1U << 7) | (1U << 8) |
        (1U << 9) | (1U << 13) | (1U << 16) | (1U << 17) | (1U << 24) | (1U << 26) |
        (1U << 27) | (1U << 28) | (1U << 29) | (1U << 30);
    const uint32_t attention = read32(buffer + kAttentionOffset);
    if (attention & kBadAttention) {
        dropReason = DropReason::Attention;
        badWord = attention;
        return false;
    }
    const uint32_t fragInfo = read32(buffer + 8);
    if (fragInfo) {
        dropReason = DropReason::FragInfo;
        badWord = fragInfo;
        return false;
    }
    const uint32_t msduEnd = read32(buffer + 56);
    const bool isFirst = (msduEnd & (1U << 14)) != 0;
    const bool isLast = (msduEnd & (1U << 15)) != 0;
    if ((msduEnd & (1U << 18)) || (!allowAmsdu && !(isFirst && isLast))) {
        dropReason = DropReason::Continuation;
        badWord = msduEnd;
        return false;
    }

    constexpr uint32_t kProtectedMpdu = 1U << 13;
    const bool encrypted = (read32(buffer + 12) & kProtectedMpdu) != 0;
    const uint16_t length = read16(entry + 4);
    const uint32_t rawFormat = (read32(buffer + 32) >> 8) & 3U;
    const auto format = static_cast<Decap>(rawFormat);
    if (!length || length > kBufferSize - kPayloadOffset ||
        (format != Decap::NativeWifi && format != Decap::Ethernet && format != Decap::Dot3Snap)) {
        dropReason = DropReason::BadFormat;
        badWord = (rawFormat << 16) | length;
        return false;
    }
    out = {buffer + kPayloadOffset, length, peer, vdev, format, encrypted, isFirst, isLast};
    return true;
}

// Validate a single standalone, intact MSDU DMA buffer.
inline bool inOrderPayload(const uint8_t *indication, const uint8_t *entry,
                           const uint8_t *buffer, Payload &out)
{
    DropReason dropReason = DropReason::None;
    uint32_t badWord = 0;
    return inspectInOrderMsdu(indication, entry, buffer, out, false, dropReason, badWord);
}
#endif

class BufferPool {
public:
    bool canPost(uint16_t count) const { return count <= kRingSize - fPostedCount; }
    // The pool is larger than the posted ring so a completion gets a fresh
    // slot on refill. Avoid immediately reusing a completed DMA address.
    bool postNext(uint16_t &slot)
    {
        for (uint16_t i = 0; i < kRingSize; ++i) {
            const uint16_t candidate = fNext;
            fNext = nextIndex(fNext);
            if (fPosted[candidate]) continue;
            fPosted[candidate] = true;
            ++fPostedCount;
            slot = candidate;
            return true;
        }
        return false;
    }

    bool claim(uint16_t slot)
    {
        if (!fPosted[slot]) return false;
        fPosted[slot] = false;
        --fPostedCount;
        return true;
    }

    void restore(uint16_t slot)
    {
        fPosted[slot] = true;
        ++fPostedCount;
    }

private:
    bool fPosted[kRingSize] = {};
    uint16_t fPostedCount = 0;
    uint16_t fNext = 0;
};

// ath10k's HTT-TLV 32-bit in-order indication has an eight-byte header
// (including the message type) followed by eight bytes per MSDU descriptor.
inline bool claimInOrderBuffers(const uint8_t *message, size_t length, uint64_t poolAddress,
                                BufferPool &pool, uint16_t *slots, size_t slotCapacity,
                                uint16_t &count)
{
    constexpr uint64_t addressLimit = 1ULL << 32;
    count = 0;
    if (!message || !slots || length < kInOrderHeaderSize ||
        message[0] != kInOrderAddressIndication || !poolAddress ||
        poolAddress > addressLimit - kPoolSize) {
        return false;
    }

    const uint16_t entries = static_cast<uint16_t>(message[6] | (message[7] << 8));
    if (!entries || entries > (length - kInOrderHeaderSize) / kInOrderEntrySize ||
        entries > slotCapacity || entries > kFillLevel) {
        return false;
    }

    while (count < entries) {
        const uint8_t *entry = message + kInOrderHeaderSize + count * kInOrderEntrySize;
        const uint32_t address = static_cast<uint32_t>(entry[0]) |
            (static_cast<uint32_t>(entry[1]) << 8) |
            (static_cast<uint32_t>(entry[2]) << 16) |
            (static_cast<uint32_t>(entry[3]) << 24);
        if (address < poolAddress) break;
        const uint64_t offset = address - poolAddress;
        if (offset > kPoolSize - kBufferSize || offset % kBufferSize != 0) break;
        const auto slot = static_cast<uint16_t>(offset / kBufferSize);
        if (!pool.claim(slot)) break;
        slots[count++] = slot;
    }
    if (count == entries) return true;

    // Short, duplicate, or unposted descriptors must leave ownership intact.
    while (count) pool.restore(slots[--count]);
    return false;
}

} // namespace QCAHTTRx

#endif
