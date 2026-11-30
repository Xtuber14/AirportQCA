#ifndef QCA_WPA2_HPP
#define QCA_WPA2_HPP

#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "QCAEapolM1.hpp"
#include "QCARsn.hpp"

namespace QCAWpa2 {

enum class FinishError : uint8_t {
    None = 0,
    Stage,
    Param,
    GroupCipher,
    PacketLen,
    KeyInfo,
    KeyLength,
    Replay,
    Anonce,
    Rsc,
    WrapLen,
    Mic,
    Unwrap,
    KeyData,
    RsnMismatch,
    MissingRsn,
    BadGtk,
    MissingGtk
};

inline const char *finishErrorCode(FinishError error)
{
    switch (error) {
        case FinishError::None: return "ok";
        case FinishError::Stage: return "stg";
        case FinishError::Param: return "prm";
        case FinishError::GroupCipher: return "gc";
        case FinishError::PacketLen: return "len";
        case FinishError::KeyInfo: return "ki";
        case FinishError::KeyLength: return "kl";
        case FinishError::Replay: return "rep";
        case FinishError::Anonce: return "an";
        case FinishError::Rsc: return "rsc";
        case FinishError::WrapLen: return "wl";
        case FinishError::Mic: return "mic";
        case FinishError::Unwrap: return "aes";
        case FinishError::KeyData: return "kd";
        case FinishError::RsnMismatch: return "rsn";
        case FinishError::MissingRsn: return "mrsn";
        case FinishError::BadGtk: return "bgtk";
        case FinishError::MissingGtk: return "mgtk";
    }
    return "unk";
}

// Limited to WPA2-PSK, CCMP-128 pairwise and group, and descriptor version 2.
// Callers verify the ingress station/AP addresses and provide a fresh SNonce.
struct Crypto {
    void *context;
    bool (*hmacSha1)(void *, const uint8_t *, size_t, const uint8_t *, size_t, uint8_t *);
    // Verify the RFC 3394 integrity value and write exactly the requested size.
    bool (*unwrapAes128)(void *, const uint8_t *, const uint8_t *, size_t, uint8_t *, size_t);
};

inline void wipe(uint8_t *bytes, size_t length)
{
    volatile uint8_t *p = bytes;
    while (length--) *p++ = 0;
}

struct Keys {
    uint8_t pairwise[16] = {};
    uint8_t group[32] = {};
    uint8_t kck[16] = {};
    uint8_t kek[16] = {};
    uint8_t replay[8] = {};
    uint8_t groupRsc[6] = {};
    uint8_t groupCipher = 0;
    uint8_t groupLength = 0;
    uint8_t groupIndex = 0;

    Keys() = default;
    Keys(const Keys &) = delete;
    Keys &operator=(const Keys &) = delete;
    ~Keys() { clear(); }

    void clear()
    {
        wipe(pairwise, sizeof(pairwise));
        wipe(group, sizeof(group));
        wipe(kck, sizeof(kck));
        wipe(kek, sizeof(kek));
        wipe(replay, sizeof(replay));
        wipe(groupRsc, sizeof(groupRsc));
        groupCipher = 0;
        groupLength = 0;
        groupIndex = 0;
    }
};

namespace detail {

constexpr size_t kLengthOffset = 2;
constexpr size_t kKeyInfo = 5;
constexpr size_t kKeyLength = 7;
constexpr size_t kReplay = 9;
constexpr size_t kNonce = 17;
constexpr size_t kRsc = 65;
constexpr size_t kMic = 81;
constexpr size_t kKeyDataLength = 97;
constexpr size_t kFixed = QCAEapolM1::kFixedKeyLength;
constexpr size_t kMaxKeyData = 512;
constexpr size_t kApRsnMax = QCARsn::kMaxApIELength;

template<size_t N>
struct Secret {
    uint8_t bytes[N] = {};
    Secret() = default;
    Secret(const Secret &) = delete;
    Secret &operator=(const Secret &) = delete;
    ~Secret() { wipe(bytes, N); }
};

inline void writeBE16(uint8_t *p, uint16_t v)
{
    p[0] = static_cast<uint8_t>(v >> 8);
    p[1] = static_cast<uint8_t>(v);
}

inline bool equalMic(const uint8_t *a, const uint8_t *b)
{
    volatile uint8_t difference = 0;
    for (size_t i = 0; i < 16; ++i) difference |= a[i] ^ b[i];
    return difference == 0;
}

inline bool nonzero(const uint8_t *p, size_t n)
{
    uint8_t any = 0;
    for (size_t i = 0; i < n; ++i) any |= p[i];
    return any != 0;
}

inline void sortedPair(uint8_t *out, const uint8_t *a, const uint8_t *b, size_t n)
{
    const bool aFirst = memcmp(a, b, n) < 0;
    memcpy(out, aFirst ? a : b, n);
    memcpy(out + n, aFirst ? b : a, n);
}

inline bool derivePtk(const Crypto &crypto, const uint8_t *pmk, const uint8_t *station,
                      const uint8_t *ap, const uint8_t *snonce, const uint8_t *anonce,
                      uint8_t (&ptk)[48])
{
    // The SHA-1 PRF includes the label's terminating NUL and a one-byte
    // counter after the sorted addresses and sorted nonces.
    constexpr char label[] = "Pairwise key expansion";
    Secret<sizeof(label) + 12 + 64 + 1> input;
    memcpy(input.bytes, label, sizeof(label));
    sortedPair(input.bytes + sizeof(label), station, ap, 6);
    sortedPair(input.bytes + sizeof(label) + 12, snonce, anonce, 32);

    Secret<20> hash;
    size_t cursor = 0;
    for (uint8_t i = 0; cursor < sizeof(ptk); ++i) {
        input.bytes[sizeof(input.bytes) - 1] = i;
        if (!crypto.hmacSha1(crypto.context, pmk, 32, input.bytes, sizeof(input.bytes), hash.bytes))
            return false;
        const size_t remaining = sizeof(ptk) - cursor;
        const size_t amount = remaining < sizeof(hash.bytes) ? remaining : sizeof(hash.bytes);
        memcpy(ptk + cursor, hash.bytes, amount);
        cursor += amount;
    }
    return true;
}

inline void makeReply(uint8_t *reply, const uint8_t *request, uint16_t info, size_t keyDataSize)
{
    memset(reply, 0, kFixed + keyDataSize);
    reply[0] = request[0];
    reply[1] = 3; // EAPOL-Key.
    writeBE16(reply + kLengthOffset, static_cast<uint16_t>(kFixed + keyDataSize - 4));
    reply[4] = 2; // RSN Key Descriptor.
    writeBE16(reply + kKeyInfo, info);
    memcpy(reply + kReplay, request + kReplay, 8);
    writeBE16(reply + kKeyDataLength, static_cast<uint16_t>(keyDataSize));
}

inline bool signReply(const Crypto &crypto, const uint8_t *kck, uint8_t *reply, size_t size)
{
    Secret<20> hash;
    if (!crypto.hmacSha1(crypto.context, kck, 16, reply, size, hash.bytes))
        return false;
    memcpy(reply + kMic, hash.bytes, 16);
    return true;
}

inline size_t expectedGroupKeyLength(uint8_t groupCipher)
{
    if (groupCipher == QCARsn::kCcmp128) return 16;
    if (groupCipher == QCARsn::kTkip) return 32;
    return 0;
}

inline void exportGroupKey(uint8_t groupCipher, const uint8_t *gtk, uint8_t (&out)[32])
{
    memset(out, 0, sizeof(out));
    if (groupCipher == QCARsn::kTkip) {
        // IEEE 802.11i GTK KDE puts Auth-Tx MIC (STA Rx) at +16 and Auth-Rx (STA Tx) at +24.
        // QCA WMI/ath10k expects STA Tx MIC at +16 and STA Rx MIC at +24.
        memcpy(out, gtk, 16);
        memcpy(out + 16, gtk + 24, 8);
        memcpy(out + 24, gtk + 16, 8);
    } else if (groupCipher == QCARsn::kCcmp128) {
        memcpy(out, gtk, 16);
    }
}

// Return the group key bytes only when unique, authenticated GTK KDE (and optional
// RSN IE match for M3) validates cleanly. Other well-formed, authenticated IEs are ignored.
inline const uint8_t *findGroupKey(const uint8_t *plaintext, size_t length, const uint8_t *apRsn,
                                   size_t apRsnLength, bool requireRsn, size_t expectedKeyLength,
                                   uint8_t &index, FinishError *error = nullptr)
{
    auto fail = [&](FinishError reason) -> const uint8_t * {
        if (error) *error = reason;
        return nullptr;
    };
    constexpr uint8_t kGroupSelector[] = {0, 0x0f, 0xac, 1};
    bool seenRsn = false;
    const uint8_t *gtk = nullptr;
    for (size_t offset = 0; offset < length;) {
        const size_t remaining = length - offset;
        const uint8_t *ie = plaintext + offset;
        // RFC 3394 key data padding in EAPOL-Key is a vendor IE marker
        // followed by zeroes. A lone vendor marker is also a valid pad.
        if (ie[0] == 221 && (remaining == 1 || ie[1] == 0)) {
            if (nonzero(ie + 1, remaining - 1)) return fail(FinishError::KeyData);
            break;
        }
        if (remaining < 2 || ie[1] > remaining - 2) return fail(FinishError::KeyData);
        const size_t elementSize = size_t(ie[1]) + 2;
        if (requireRsn && ie[0] == QCARsn::kElementId) {
            if (seenRsn || elementSize != apRsnLength || memcmp(ie, apRsn, apRsnLength) != 0)
                return fail(FinishError::RsnMismatch);
            seenRsn = true;
        } else if (ie[0] == 221 && ie[1] >= sizeof(kGroupSelector) &&
                   memcmp(ie + 2, kGroupSelector, sizeof(kGroupSelector)) == 0) {
            // Infrastructure stations use the GTK for receive. Ignore the
            // Tx flag, but reject reserved bits and indexes reserved here.
            if (gtk || ie[1] != 6 + expectedKeyLength || (ie[6] & 0xf8) || ie[7] || !(ie[6] & 3))
                return fail(FinishError::BadGtk);
            index = ie[6] & 3;
            gtk = ie + 8;
        }
        offset += elementSize;
    }
    if (requireRsn && !seenRsn) return fail(FinishError::MissingRsn);
    return gtk ? gtk : fail(FinishError::MissingGtk);
}

} // namespace detail

class Handshake {
public:
    static constexpr size_t kMessage2Size = detail::kFixed + QCARsn::kAssociationIELength;
    static constexpr size_t kMessage4Size = detail::kFixed;

    Handshake() = default;
    Handshake(const Handshake &) = delete;
    Handshake &operator=(const Handshake &) = delete;
    ~Handshake() { clear(); }

    // One attempt per object until clear(). Callers must never restart with
    // the same SNonce, reinstall exported keys, or authorize the data port
    // merely because this helper produced an M4.
    bool begin(const Crypto &crypto, const uint8_t *pmk32, const uint8_t *station6,
               const uint8_t *ap6, const QCARsn::Profile &stationRsn, const uint8_t *snonce32,
               const uint8_t *m1, size_t m1Length, uint8_t *m2, size_t m2Capacity,
               size_t &m2Length)
    {
        m2Length = 0;
        if (fStage != Stage::Idle || !crypto.hmacSha1 || !crypto.unwrapAes128 || !pmk32 ||
            !snonce32 || !m1 || !m2 || m2Capacity < kMessage2Size ||
            !QCAEapolM1::isUnicast(station6) || !QCAEapolM1::isUnicast(ap6) ||
            memcmp(station6, ap6, 6) == 0 || !QCAEapolM1::isKeyMessage1(m1, m1Length) ||
            !detail::nonzero(snonce32, 32) || memcmp(snonce32, m1 + detail::kNonce, 32) == 0)
            return false;

        const size_t apRsnLength = stationRsn.apIELength;
        QCARsn::Profile offered;
        if (apRsnLength > sizeof(fApRsn) ||
            QCARsn::selectWpa2Personal(stationRsn.apIE, apRsnLength, offered) != QCARsn::Status::Selected ||
            !detail::expectedGroupKeyLength(offered.groupCipher) ||
            stationRsn.groupCipher != offered.groupCipher ||
            memcmp(stationRsn.associationIE, offered.associationIE, sizeof(offered.associationIE)) != 0)
            return false;

        detail::Secret<48> ptk;
        if (!detail::derivePtk(crypto, pmk32, station6, ap6, snonce32, m1 + detail::kNonce, ptk.bytes))
            return false;

        detail::Secret<kMessage2Size> reply;
        detail::makeReply(reply.bytes, m1, 0x010a, QCARsn::kAssociationIELength);
        memcpy(reply.bytes + detail::kNonce, snonce32, 32);
        memcpy(reply.bytes + detail::kFixed, stationRsn.associationIE, QCARsn::kAssociationIELength);
        if (!detail::signReply(crypto, ptk.bytes, reply.bytes, sizeof(reply.bytes))) return false;

        memcpy(fPtk, ptk.bytes, sizeof(fPtk));
        memcpy(fAnonce, m1 + detail::kNonce, sizeof(fAnonce));
        memcpy(fReplay, m1 + detail::kReplay, sizeof(fReplay));
        memcpy(fApRsn, stationRsn.apIE, apRsnLength);
        fApRsnLength = apRsnLength;
        fGroupCipher = offered.groupCipher;
        memcpy(m2, reply.bytes, sizeof(reply.bytes));
        m2Length = sizeof(reply.bytes);
        fStage = Stage::AwaitM3;
        return true;
    }

    // Writes keys and M4 only on success. A second valid M3 never exports
    // keys again. Use rekeyGroup() afterwards for AP GTK rotation.
    bool finish(const Crypto &crypto, const uint8_t *m3, size_t m3Length, Keys &keys,
                uint8_t *m4, size_t m4Capacity, size_t &m4Length,
                FinishError *error = nullptr)
    {
        using QCAEapolM1::readBe16;
        if (error) *error = FinishError::None;
        auto fail = [&](FinishError reason) {
            if (error) *error = reason;
            return false;
        };
        m4Length = 0;
        if (fStage != Stage::AwaitM3) return fail(FinishError::Stage);
        if (!crypto.hmacSha1 || !crypto.unwrapAes128 || !m4 || m4Capacity < kMessage4Size)
            return fail(FinishError::Param);
        const size_t expectedGroupLen = detail::expectedGroupKeyLength(fGroupCipher);
        if (!expectedGroupLen) return fail(FinishError::GroupCipher);
        const size_t wireLength = QCAEapolM1::keyPacketLength(m3, m3Length);
        if (!wireLength) return fail(FinishError::PacketLen);
        if (readBe16(m3 + detail::kKeyInfo) != 0x13ca) return fail(FinishError::KeyInfo);
        if (readBe16(m3 + detail::kKeyLength) != 16) return fail(FinishError::KeyLength);
        if (memcmp(m3 + detail::kReplay, fReplay, sizeof(fReplay)) <= 0) return fail(FinishError::Replay);
        if (memcmp(m3 + detail::kNonce, fAnonce, sizeof(fAnonce)) != 0) return fail(FinishError::Anonce);
        if (m3[detail::kRsc + 6] || m3[detail::kRsc + 7]) return fail(FinishError::Rsc);

        const size_t wrapped = wireLength - detail::kFixed;
        if (wrapped < 24 || wrapped > detail::kMaxKeyData || wrapped % 8) return fail(FinishError::WrapLen);

        if (!checkMessage3Mic(crypto, m3, wireLength)) return fail(FinishError::Mic);

        detail::Secret<detail::kMaxKeyData - 8> plaintext;
        const size_t plaintextLength = wrapped - 8;
        if (!crypto.unwrapAes128(crypto.context, fPtk + 16, m3 + detail::kFixed,
                                 wrapped, plaintext.bytes, plaintextLength))
            return fail(FinishError::Unwrap);
        uint8_t index = 0;
        const uint8_t *gtk = detail::findGroupKey(plaintext.bytes, plaintextLength,
                                                  fApRsn, fApRsnLength, true,
                                                  expectedGroupLen, index, error);
        if (!gtk) return false;

        detail::Secret<kMessage4Size> reply;
        detail::makeReply(reply.bytes, m3, 0x030a, 0);
        if (!detail::signReply(crypto, fPtk, reply.bytes, sizeof(reply.bytes))) return false;

        keys.clear();
        memcpy(keys.pairwise, fPtk + 32, sizeof(keys.pairwise));
        memcpy(keys.kck, fPtk, sizeof(keys.kck));
        memcpy(keys.kek, fPtk + 16, sizeof(keys.kek));
        memcpy(keys.replay, m3 + detail::kReplay, sizeof(keys.replay));
        detail::exportGroupKey(fGroupCipher, gtk, keys.group);
        memcpy(keys.groupRsc, m3 + detail::kRsc, sizeof(keys.groupRsc));
        keys.groupCipher = fGroupCipher;
        keys.groupLength = static_cast<uint8_t>(expectedGroupLen);
        keys.groupIndex = index;
        memcpy(m4, reply.bytes, sizeof(reply.bytes));
        m4Length = sizeof(reply.bytes);
        clear();
        fStage = Stage::Complete;
        return true;
    }

    // Handle AP-initiated WPA2 Group Key Handshake message 1 while connected.
    static bool processGroupRekey(const Crypto &crypto, const uint8_t *m1, size_t m1Length,
                                  Keys &keys, uint8_t *m2, size_t m2Capacity, size_t &m2Length)
    {
        using QCAEapolM1::readBe16;
        m2Length = 0;
        if (!crypto.hmacSha1 || !crypto.unwrapAes128 || !m2 || m2Capacity < kMessage4Size)
            return false;
        const size_t expectedGroupLen = detail::expectedGroupKeyLength(keys.groupCipher);
        if (!expectedGroupLen || !detail::nonzero(keys.kck, sizeof(keys.kck))) return false;
        const size_t wireLength = QCAEapolM1::keyPacketLength(m1, m1Length);
        if (!wireLength) return false;
        const uint16_t keyInfo = readBe16(m1 + detail::kKeyInfo);
        // RSN Group Key Message 1: KeyDesc=2, Group(bit3=0), ACK(bit7=1), MIC(bit8=1),
        // Secure(bit9=1), Encrypted(bit12=1) -> 0x1382 (accepting 0x0382 only if AP cleared Ack-style bits? No, 0x1382).
        if ((keyInfo & 0xffcf) != 0x1382 ||
            memcmp(m1 + detail::kReplay, keys.replay, sizeof(keys.replay)) <= 0 ||
            m1[detail::kRsc + 6] || m1[detail::kRsc + 7])
            return false;

        const size_t wrapped = wireLength - detail::kFixed;
        if (wrapped < 24 || wrapped > detail::kMaxKeyData || wrapped % 8) return false;

        detail::Secret<detail::kFixed + detail::kMaxKeyData> input;
        detail::Secret<20> hash;
        memcpy(input.bytes, m1, wireLength);
        memset(input.bytes + detail::kMic, 0, 16);
        if (!crypto.hmacSha1(crypto.context, keys.kck, 16, input.bytes, wireLength, hash.bytes) ||
            !detail::equalMic(m1 + detail::kMic, hash.bytes))
            return false;

        detail::Secret<detail::kMaxKeyData - 8> plaintext;
        const size_t plaintextLength = wrapped - 8;
        if (!crypto.unwrapAes128(crypto.context, keys.kek, m1 + detail::kFixed,
                                 wrapped, plaintext.bytes, plaintextLength))
            return false;

        uint8_t index = 0;
        const uint8_t *gtk = detail::findGroupKey(plaintext.bytes, plaintextLength,
                                                  nullptr, 0, false, expectedGroupLen, index);
        if (!gtk) return false;

        detail::Secret<kMessage4Size> reply;
        detail::makeReply(reply.bytes, m1, 0x0302, 0);
        if (!detail::signReply(crypto, keys.kck, reply.bytes, sizeof(reply.bytes))) return false;

        memcpy(keys.replay, m1 + detail::kReplay, sizeof(keys.replay));
        detail::exportGroupKey(keys.groupCipher, gtk, keys.group);
        memcpy(keys.groupRsc, m1 + detail::kRsc, sizeof(keys.groupRsc));
        keys.groupLength = static_cast<uint8_t>(expectedGroupLen);
        keys.groupIndex = index;
        memcpy(m2, reply.bytes, sizeof(reply.bytes));
        m2Length = sizeof(reply.bytes);
        return true;
    }

    void clear()
    {
        wipe(fPtk, sizeof(fPtk));
        wipe(fAnonce, sizeof(fAnonce));
        wipe(fReplay, sizeof(fReplay));
        wipe(fApRsn, sizeof(fApRsn));
        fApRsnLength = 0;
        fGroupCipher = 0;
        fStage = Stage::Idle;
    }

private:
    enum class Stage { Idle, AwaitM3, Complete };

    bool checkMessage3Mic(const Crypto &crypto, const uint8_t *m3, size_t length) const
    {
        detail::Secret<detail::kFixed + detail::kMaxKeyData> input;
        detail::Secret<20> hash;
        memcpy(input.bytes, m3, length);
        memset(input.bytes + detail::kMic, 0, 16);
        return crypto.hmacSha1(crypto.context, fPtk, 16, input.bytes, length, hash.bytes) &&
               detail::equalMic(m3 + detail::kMic, hash.bytes);
    }

    uint8_t fPtk[48] = {};
    uint8_t fAnonce[32] = {};
    uint8_t fReplay[8] = {};
    uint8_t fApRsn[detail::kApRsnMax] = {};
    size_t fApRsnLength = 0;
    uint8_t fGroupCipher = 0;
    Stage fStage = Stage::Idle;
};

} // namespace QCAWpa2

#endif
