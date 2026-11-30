#ifndef QCA_JOIN_DIAG_HPP
#define QCA_JOIN_DIAG_HPP

#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "QCAScanChannels.hpp"

namespace QCAJoinDiag {

struct TxPauseState {
    uint32_t pausedVdevMask = 0;

    bool isPaused(uint8_t vdevId) const
    {
        return vdevId < 32 && (pausedVdevMask & (1U << vdevId)) != 0;
    }

    void applyEvent(uint32_t action, uint32_t vdevMap)
    {
        // WMI_TLV_TX_PAUSE_ACTION_STOP = 0; WAKE/unstop = non-zero.
        if (action == 0) {
            pausedVdevMask |= vdevMap;
        } else {
            pausedVdevMask &= ~vdevMap;
        }
    }

    void clearVdev(uint8_t vdevId)
    {
        if (vdevId < 32) {
            pausedVdevMask &= ~(1U << vdevId);
        }
    }
};

template <size_t Capacity = 48>
struct Token {
    static_assert(Capacity >= 2, "Token requires null terminator");
    char text[Capacity] = {};
    size_t len = 0;

    Token &ch(char c)
    {
        if (len + 1 < Capacity) {
            text[len++] = c;
            text[len] = '\0';
        }
        return *this;
    }

    Token &str(const char *s)
    {
        if (!s) return *this;
        while (*s && len + 1 < Capacity) {
            text[len++] = *s++;
        }
        text[len] = '\0';
        return *this;
    }

    Token &dec(uint32_t value) { return appendInt(value, 10); }
    Token &hex(uint32_t value) { return appendInt(value, 16); }

private:
    Token &appendInt(uint32_t value, uint32_t base)
    {
        char digits[16];
        size_t n = 0;
        do {
            const uint32_t d = value % base;
            digits[n++] = static_cast<char>(d < 10 ? ('0' + d) : ('a' + (d - 10)));
            value /= base;
        } while (value && n < sizeof(digits));
        while (n && len + 1 < Capacity) {
            text[len++] = digits[--n];
        }
        text[len] = '\0';
        return *this;
    }
};

template <size_t Capacity>
struct TraceLog {
    static_assert(Capacity >= 3, "TraceLog requires room for overflow marker");
    char text[Capacity] = {};
    size_t len = 0;
    bool overflowed = false;

    void reset()
    {
        text[0] = '\0';
        len = 0;
        overflowed = false;
    }

    template <size_t OtherCapacity>
    void assign(const TraceLog<OtherCapacity> &other)
    {
        if (other.len < Capacity) {
            memcpy(text, other.text, other.len + 1);
            len = other.len;
            overflowed = other.overflowed;
        } else {
            memcpy(text, other.text, Capacity - 2);
            text[Capacity - 2] = '+';
            text[Capacity - 1] = '\0';
            len = Capacity - 1;
            overflowed = true;
        }
    }

    void append(const char *token)
    {
        if (!token || !token[0] || overflowed) return;
        const size_t tokenLen = strlen(token);
        const size_t sep = len > 0 ? 1 : 0;
        if (len + sep + tokenLen + 1 > Capacity) {
            overflowed = true;
            if (len + 1 < Capacity) {
                text[len++] = '+';
                text[len] = '\0';
            } else {
                text[Capacity - 2] = '+';
                text[Capacity - 1] = '\0';
            }
            return;
        }
        if (sep) text[len++] = ' ';
        memcpy(text + len, token, tokenLen);
        len += tokenLen;
        text[len] = '\0';
    }
};

struct RetryBudget {
    uint64_t nextRetryAt = 0;
    uint8_t attempts = 0;
    uint8_t maxAttempts = 1;
    bool retryRequested = false;

    void reset()
    {
        nextRetryAt = 0;
        attempts = 0;
        maxAttempts = 1;
        retryRequested = false;
    }

    void start(uint64_t retryAt, uint8_t limit)
    {
        attempts = 1;
        maxAttempts = limit;
        retryRequested = false;
        nextRetryAt = retryAt;
    }

    void onTxFailed()
    {
        retryRequested = true;
    }

    bool shouldRetry(uint64_t now, bool txBusy, bool paused) const
    {
        return !txBusy && !paused && attempts && attempts < maxAttempts &&
               (retryRequested || now >= nextRetryAt);
    }

    void onRetrySent(uint64_t retryAt)
    {
        if (attempts < maxAttempts) ++attempts;
        retryRequested = false;
        nextRetryAt = retryAt;
    }
};

struct PostM3State {
    bool active = false;
    bool m4Acked = false;
    bool ptkInstalled = false;
    bool gtkSent = false;
    bool gtkInstalled = false;

    void reset()
    {
        active = false;
        m4Acked = false;
        ptkInstalled = false;
        gtkSent = false;
        gtkInstalled = false;
    }

    void begin()
    {
        reset();
        active = true;
    }

    // Returns true when Pairwise SEC_IND advances the handshake to GTK install.
    bool onPairwiseInstalled()
    {
        if (!active || ptkInstalled) return false;
        ptkInstalled = true;
        if (gtkSent) return false;
        gtkSent = true;
        return true;
    }

    // Returns true once M4 TX completion and GTK install have both completed.
    bool onGroupInstalled()
    {
        if (!active || !ptkInstalled || gtkInstalled) return false;
        gtkInstalled = true;
        return m4Acked;
    }

    // Returns true once M4 TX completion and GTK install have both completed.
    bool onM4Acked()
    {
        if (!active || m4Acked) return false;
        m4Acked = true;
        return gtkInstalled;
    }
};

// Keep operational 2.4/5 GHz TX power at normal 20-30 dBm bounds (40-60 half-dBm)
// instead of throttling to passive-scan bring-up power (10 dBm = 20 half-dBm).
inline uint32_t selectTxPowerHalfDbm(uint32_t hwMaxTxPowerHalfDbm)
{
    if (hwMaxTxPowerHalfDbm < 40) return 40;
    if (hwMaxTxPowerHalfDbm > 60) return 60;
    return hwMaxTxPowerHalfDbm;
}

inline uint32_t encodeChannelRegInfo0(uint32_t maxPowerHalfDbm)
{
    const uint32_t clamped = maxPowerHalfDbm & 0xffU;
    return (clamped << 8) | (clamped << 16);
}

inline uint32_t encodeChannelRegInfo1(uint32_t maxPowerHalfDbm)
{
    return (maxPowerHalfDbm & 0xffU) << 8;
}

// Upstream ath10k/wmi.h WMI_HT_CAP_* bits (from WMI_SERVICE_READY).
constexpr uint32_t kWmiHtCapEnabled      = 0x0001U;
constexpr uint32_t kWmiHtCapHt20Sgi      = 0x0002U;
constexpr uint32_t kWmiHtCapDynamicSmps  = 0x0004U;
constexpr uint32_t kWmiHtCapTxStbc       = 0x0008U;
constexpr uint32_t kWmiHtCapRxStbcMask   = 0x0030U;
constexpr uint32_t kWmiHtCapRxStbcShift  = 4U;
constexpr uint32_t kWmiHtCapLdpc         = 0x0040U;
constexpr uint32_t kWmiHtCapHt40Sgi      = 0x0800U;
constexpr uint32_t kWmiHtCapRxLdpc       = 0x1000U;

// Upstream ath10k/wmi.h enum wmi_phy_mode values.
constexpr uint32_t kWmiPhyMode11A        = 0U;
constexpr uint32_t kWmiPhyMode11G        = 1U;
constexpr uint32_t kWmiPhyMode11NaHt20   = 4U;
constexpr uint32_t kWmiPhyMode11NgHt20   = 5U;
constexpr uint32_t kWmiPhyMode11NaHt40   = 6U;
constexpr uint32_t kWmiPhyMode11NgHt40   = 7U;
constexpr uint32_t kWmiPhyMode11AcVht20  = 8U;
constexpr uint32_t kWmiPhyMode11AcVht40  = 9U;
constexpr uint32_t kWmiPhyMode11AcVht80  = 10U;

// Upstream ath10k/wmi.h channel flags for HT/VHT/DFS operation.
constexpr uint32_t kWmiChanFlagDfs       = 1U << 10;
constexpr uint32_t kWmiChanFlagAllowHt   = 1U << 11;
constexpr uint32_t kWmiChanFlagAllowVht  = 1U << 12;

// Upstream ath10k/wmi-tlv.h WMI_TLV_PEER_* flags, wmi.h WMI_RC_* flags, and VHT caps.
constexpr uint32_t kWmiPeerAuth          = 0x00000001U;
constexpr uint32_t kWmiPeerQos           = 0x00000002U;
constexpr uint32_t kWmiPeerNeedPtk4Way   = 0x00000004U;
constexpr uint32_t kWmiPeerHt            = 0x00001000U;
constexpr uint32_t kWmiPeer40Mhz         = 0x00002000U;
constexpr uint32_t kWmiPeerStbc          = 0x00008000U;
constexpr uint32_t kWmiPeerLdpc          = 0x00010000U;
constexpr uint32_t kWmiPeerVht           = 0x02000000U;
constexpr uint32_t kWmiPeer80Mhz         = 0x04000000U;

constexpr uint32_t kWmiRcCw40Flag        = 0x02U;
constexpr uint32_t kWmiRcSgiFlag         = 0x04U;
constexpr uint32_t kWmiRcHtFlag          = 0x08U;
constexpr uint32_t kWmiRcTxStbcFlag      = 0x20U;

constexpr uint32_t kWmiVhtCapMaxMpduMask   = 0x00000003U;
constexpr uint32_t kWmiVhtCapChanWidthMask = 0x0000000cU;
constexpr uint32_t kWmiVhtCapRxLdpc        = 0x00000010U;
constexpr uint32_t kWmiVhtCapSgi80         = 0x00000020U;
constexpr uint32_t kWmiVhtCapSgi160        = 0x00000040U;
constexpr uint32_t kWmiVhtCapTxStbc        = 0x00000080U;
constexpr uint32_t kWmiVhtCapRxStbcMask    = 0x00000700U;
constexpr uint32_t kWmiVhtCapSuBfer        = 0x00000800U;
constexpr uint32_t kWmiVhtCapSuBfee        = 0x00001000U;
constexpr uint32_t kWmiVhtCapBfeeStsMask   = 0x0000e000U;
constexpr uint32_t kWmiVhtCapSoundDimMask  = 0x00070000U;
constexpr uint32_t kWmiVhtCapMuBfer        = 0x00080000U;
constexpr uint32_t kWmiVhtCapMuBfee        = 0x00100000U;
constexpr uint32_t kWmiVhtCapMaxAmpduMask  = 0x03800000U;
constexpr uint32_t kWmiVhtCapMaxAmpduShift = 23U;
constexpr uint32_t kWmiVhtCapRxAntPat      = 0x10000000U;
constexpr uint32_t kWmiVhtCapTxAntPat      = 0x20000000U;

struct VdevChannelConfig {
    uint32_t freq = 0;
    uint32_t center1 = 0;
    uint32_t chWidth = 20;
    uint32_t phyMode = kWmiPhyMode11G;
    uint16_t localHtCapInfo = 0;
    uint32_t localVhtCapInfo = 0;
    uint16_t localVhtMcsMap = 0xfffeU;
    bool fiveGHz = false;
    bool allowHt = false;
    bool allowVht = false;
};

using Vdev2GConfig = VdevChannelConfig;

struct PeerHtConfig {
    uint32_t peerFlags = kWmiPeerAuth;
    uint32_t peerHtCaps = 0;
    uint32_t peerVhtCaps = 0;
    uint32_t maxMpdu = 0;
    uint32_t mpduDensity = 0;
    uint32_t rateCaps = 0;
    uint32_t phyMode = kWmiPhyMode11G;
    uint32_t linkRateMbps = 54;
    uint16_t vhtRxMcsMap = 0xffffU;
    uint16_t vhtTxMcsMap = 0xffffU;
    uint8_t htRateCount = 0;
    uint8_t htRates[8] = {};
    uint8_t maxMcs = 0;
    uint8_t bwMHz = 20;
    bool isHt = false;
    bool isVht = false;
    bool isQos = false;
    bool isSgi = false;
};

// Exact ath10k_parse_mpdudensity() mapping to microsecond granularity.
inline uint32_t parseMpduDensity(uint8_t htDensity)
{
    switch (htDensity) {
    case 1:
    case 2:
    case 3:
        return 1;
    case 4:
        return 2;
    case 5:
        return 4;
    case 6:
        return 8;
    case 7:
        return 16;
    default:
        return 0;
    }
}

// Compute IEEE 802.11 HT Capabilities Info for a 1x1 QCA9377 station.
inline uint16_t buildLocalHtCapInfo(uint32_t hwHtCaps, bool allow40MHz, bool fiveGHz = false)
{
    if (!(hwHtCaps & kWmiHtCapEnabled)) return 0;
    uint16_t cap = 0x000cU; // IEEE80211_HT_CAP_SM_PS_DISABLED (3 << 2)
    if (allow40MHz) {
        cap |= 0x0002U; // SUP_WIDTH_20_40
        if (!fiveGHz) cap |= 0x1000U; // DSSS_CCK40 is 2.4 GHz only
    }
    if (hwHtCaps & kWmiHtCapHt20Sgi) cap |= 0x0020U;
    if (allow40MHz && (hwHtCaps & kWmiHtCapHt40Sgi)) cap |= 0x0040U;
    if (hwHtCaps & (kWmiHtCapLdpc | kWmiHtCapRxLdpc)) cap |= 0x0001U;
    uint32_t rxStbc = (hwHtCaps & kWmiHtCapRxStbcMask) >> kWmiHtCapRxStbcShift;
    if (rxStbc > 1U) rxStbc = 1U;
    cap |= static_cast<uint16_t>(rxStbc << 8U);
    return cap;
}

inline uint32_t buildLocalVhtCapInfo(uint32_t hwVhtCaps, uint32_t maxRxChains = 1U)
{
    if (!hwVhtCaps) return 0;
    // Clear unconfigured SU/MU beamformee capabilities alongside 160 MHz / BFER / TX-STBC bits
    // since QCA9377 1x1 STA leaves WMI_VDEV_PARAM_TXBF and BFEE_STS unconfigured.
    uint32_t cap = hwVhtCaps & ~(kWmiVhtCapChanWidthMask | kWmiVhtCapSgi160 |
                                 kWmiVhtCapTxStbc | kWmiVhtCapRxStbcMask |
                                 kWmiVhtCapSuBfer | kWmiVhtCapSuBfee |
                                 kWmiVhtCapBfeeStsMask | kWmiVhtCapSoundDimMask |
                                 kWmiVhtCapMuBfer | kWmiVhtCapMuBfee);
    if (hwVhtCaps & kWmiVhtCapRxStbcMask) {
        cap |= (maxRxChains > 1U) ? (hwVhtCaps & kWmiVhtCapRxStbcMask) : 0x00000100U;
    }
    cap |= kWmiVhtCapRxAntPat | kWmiVhtCapTxAntPat;
    if ((cap & kWmiVhtCapMaxAmpduMask) == 0) {
        cap |= (7U << kWmiVhtCapMaxAmpduShift);
    }
    return cap;
}

inline uint16_t buildLocalVhtMcsMap(uint32_t hwVhtMcs)
{
    const uint32_t ss1 = (hwVhtMcs != 0 && (hwVhtMcs & 0x3U) != 3U) ? (hwVhtMcs & 0x3U) : 2U;
    return static_cast<uint16_t>(0xfffcU | ss1);
}

inline uint8_t vht80CenterChannel(uint32_t channel)
{
    return QCAScanChannels::vht80CenterChannel(channel);
}

inline bool isValid5GHz40Pair(uint32_t channel, int8_t secChanOffset)
{
    if (!QCAScanChannels::is5GHzChannel(channel) || channel == 165 || secChanOffset == 0)
        return false;
    uint32_t base = 0;
    if (channel >= 36 && channel <= 64) base = 36;
    else if (channel >= 100 && channel <= 144) base = 100;
    else if (channel >= 149 && channel <= 161) base = 149;
    else return false;
    const uint32_t idx = (channel - base) / 4U;
    const bool even = (idx % 2U) == 0;
    return (secChanOffset > 0 && even) || (secChanOffset < 0 && !even);
}

inline VdevChannelConfig selectVdevChannelConfig(uint32_t channel, uint32_t hwHtCaps,
                                                 bool apHasHt, bool apAllow40MHz,
                                                 int8_t secChanOffset,
                                                 uint32_t hwVhtCaps = 0,
                                                 uint32_t hwVhtMcs = 0,
                                                 bool apHasVht = false,
                                                 uint8_t apVhtOpWidth = 0,
                                                 uint8_t apVhtCenterSeg0 = 0,
                                                 uint32_t rfChains = 1U)
{
    VdevChannelConfig cfg = {};
    const bool fiveGHz = QCAScanChannels::is5GHzChannel(channel);
    cfg.fiveGHz = fiveGHz;
    cfg.freq = QCAScanChannels::channelToFrequency(channel);
    if (!cfg.freq) cfg.freq = channel <= 13 ? (2407U + channel * 5U) : 2484U;
    cfg.center1 = cfg.freq;
    cfg.phyMode = fiveGHz ? kWmiPhyMode11A : kWmiPhyMode11G;

    if (!QCAScanChannels::isValidChannel(channel) || !(hwHtCaps & kWmiHtCapEnabled) || !apHasHt) {
        return cfg;
    }

    const bool valid40Plus = fiveGHz
        ? isValid5GHz40Pair(channel, secChanOffset > 0 ? 1 : 0)
        : (secChanOffset > 0 && channel <= 7);
    const bool valid40Minus = fiveGHz
        ? isValid5GHz40Pair(channel, secChanOffset < 0 ? -1 : 0)
        : (secChanOffset < 0 && channel >= 5);
    const uint8_t seg0 = fiveGHz ? vht80CenterChannel(channel) : 0;
    const bool canVht = fiveGHz && apHasVht && hwVhtCaps != 0;
    const bool use80 = canVht && seg0 != 0 && apVhtOpWidth >= 1U &&
        (apVhtOpWidth != 1U || apVhtCenterSeg0 == 0 || apVhtCenterSeg0 == seg0) &&
        (apAllow40MHz || apVhtCenterSeg0 == seg0);
    const bool use40 = use80 || (apAllow40MHz && (valid40Plus || valid40Minus));

    cfg.allowHt = true;
    cfg.allowVht = canVht;
    cfg.chWidth = use80 ? 80U : (use40 ? 40U : 20U);
    if (use80) {
        cfg.center1 = 5000U + static_cast<uint32_t>(seg0) * 5U;
    } else if (use40) {
        cfg.center1 = valid40Plus ? cfg.freq + 10U : cfg.freq - 10U;
    }
    if (canVht) {
        cfg.phyMode = use80 ? kWmiPhyMode11AcVht80
                            : (use40 ? kWmiPhyMode11AcVht40 : kWmiPhyMode11AcVht20);
        cfg.localVhtCapInfo = buildLocalVhtCapInfo(hwVhtCaps, rfChains);
        cfg.localVhtMcsMap = buildLocalVhtMcsMap(hwVhtMcs);
    } else {
        cfg.phyMode = fiveGHz
            ? (use40 ? kWmiPhyMode11NaHt40 : kWmiPhyMode11NaHt20)
            : (use40 ? kWmiPhyMode11NgHt40 : kWmiPhyMode11NgHt20);
    }
    cfg.localHtCapInfo = buildLocalHtCapInfo(hwHtCaps, use40, fiveGHz);
    return cfg;
}

inline Vdev2GConfig selectVdev2GConfig(uint32_t channel, uint32_t hwHtCaps,
                                       bool apHasHt, bool apAllow40MHz,
                                       int8_t secChanOffset)
{
    return selectVdevChannelConfig(channel, hwHtCaps, apHasHt, apAllow40MHz, secChanOffset);
}

inline uint8_t intersectVhtMcsCode(uint8_t localCode, uint16_t peerMap)
{
    const uint8_t peerCode = static_cast<uint8_t>(peerMap & 0x03U);
    if (peerCode == 3U) return localCode;
    return (peerCode < localCode) ? peerCode : localCode;
}

inline PeerHtConfig negotiatePeerConfig(const VdevChannelConfig &vdev, uint32_t hwHtCaps,
                                        bool wpa2, bool apHasWmm, bool apHasHt,
                                        uint16_t apHtCapInfo, uint8_t apAmpduParams,
                                        uint8_t apMcsRxMask0, bool apHasVht = false,
                                        uint32_t apVhtCapInfo = 0,
                                        uint16_t apVhtRxMcsMap = 0xffffU,
                                        uint16_t apVhtTxMcsMap = 0xffffU)
{
    PeerHtConfig out = {};
    out.phyMode = vdev.fiveGHz ? kWmiPhyMode11A : kWmiPhyMode11G;
    out.isQos = apHasWmm || (vdev.allowHt && apHasHt);
    out.peerFlags = kWmiPeerAuth |
        (out.isQos ? kWmiPeerQos : 0U) |
        (wpa2 ? kWmiPeerNeedPtk4Way : 0U);
    if (!vdev.allowHt || !apHasHt || !(hwHtCaps & kWmiHtCapEnabled) || !vdev.localHtCapInfo) {
        return out;
    }

    const bool useVht = vdev.fiveGHz && vdev.allowVht && apHasVht &&
                        vdev.localVhtCapInfo != 0 && apVhtCapInfo != 0;
    const bool use80 = useVht && (vdev.chWidth >= 80U);
    const bool use40 = use80 || ((vdev.chWidth >= 40U) &&
        ((vdev.localHtCapInfo & 0x0002U) != 0) && ((apHtCapInfo & 0x0002U) != 0));
    uint16_t htCaps = 0x000cU; // SMPS disabled
    if (vdev.localHtCapInfo & apHtCapInfo & 0x0001U) {
        htCaps |= 0x0001U;
        out.peerFlags |= kWmiPeerLdpc;
    }
    if (use40) {
        htCaps |= 0x0002U | (vdev.localHtCapInfo & apHtCapInfo & 0x1000U);
        out.peerFlags |= kWmiPeer40Mhz;
        out.rateCaps |= kWmiRcCw40Flag;
    }
    const bool sgi20 = (vdev.localHtCapInfo & apHtCapInfo & 0x0020U) != 0;
    const bool sgi40 = use40 && ((vdev.localHtCapInfo & apHtCapInfo & 0x0040U) != 0);
    if (sgi20) htCaps |= 0x0020U;
    if (sgi40) htCaps |= 0x0040U;
    const bool htSgi = use40 ? sgi40 : sgi20;
    bool stbc = (vdev.localHtCapInfo & 0x0300U) && (apHtCapInfo & 0x0080U);
    if (stbc) htCaps |= 0x0080U; // STA RX STBC matches AP TX STBC

    out.isHt = true;
    out.bwMHz = use80 ? 80U : (use40 ? 40U : 20U);
    out.peerFlags |= kWmiPeerHt;
    out.peerHtCaps = htCaps;
    out.rateCaps |= kWmiRcHtFlag;
    out.maxMpdu = (1U << (13U + (apAmpduParams & 0x03U))) - 1U;
    out.mpduDensity = parseMpduDensity((apAmpduParams >> 2U) & 0x07U);

    for (uint8_t i = 0; i < 8U; ++i) {
        if (apMcsRxMask0 & (1U << i)) {
            out.htRates[out.htRateCount++] = i;
            out.maxMcs = i;
        }
    }
    if (out.htRateCount == 0) {
        for (uint8_t i = 0; i < 8U; ++i) out.htRates[i] = i;
        out.htRateCount = 8U;
        out.maxMcs = 7U;
    }

    if (useVht) {
        out.isVht = true;
        out.peerFlags |= kWmiPeerVht;
        if (use80) out.peerFlags |= kWmiPeer80Mhz;

        const uint32_t localMaxMpdu = vdev.localVhtCapInfo & kWmiVhtCapMaxMpduMask;
        const uint32_t apMaxMpdu = apVhtCapInfo & kWmiVhtCapMaxMpduMask;
        uint32_t vhtCaps = (apMaxMpdu < localMaxMpdu) ? apMaxMpdu : localMaxMpdu;
        if (vhtCaps > 2U) vhtCaps = 2U;
        if (vdev.localVhtCapInfo & apVhtCapInfo & kWmiVhtCapRxLdpc) {
            vhtCaps |= kWmiVhtCapRxLdpc;
            out.peerFlags |= kWmiPeerLdpc;
        }
        const bool sgi80 = (vdev.localVhtCapInfo & apVhtCapInfo & kWmiVhtCapSgi80) != 0;
        if (sgi80) vhtCaps |= kWmiVhtCapSgi80;
        if ((vdev.localVhtCapInfo & kWmiVhtCapRxStbcMask) && (apVhtCapInfo & kWmiVhtCapTxStbc)) {
            vhtCaps |= kWmiVhtCapTxStbc;
            stbc = true;
        }
        vhtCaps |= (apVhtCapInfo & (kWmiVhtCapSuBfer | kWmiVhtCapSoundDimMask |
                                    kWmiVhtCapMaxAmpduMask | kWmiVhtCapRxAntPat |
                                    kWmiVhtCapTxAntPat));
        out.peerVhtCaps = vhtCaps;

        const uint32_t vhtExp = (apVhtCapInfo & kWmiVhtCapMaxAmpduMask) >> kWmiVhtCapMaxAmpduShift;
        const uint32_t vhtMaxMpdu = (1U << (13U + vhtExp)) - 1U;
        if (vhtMaxMpdu > out.maxMpdu) out.maxMpdu = vhtMaxMpdu;

        const uint8_t localSs1 = static_cast<uint8_t>(vdev.localVhtMcsMap & 0x03U);
        const uint8_t txSs1 = intersectVhtMcsCode(localSs1, apVhtRxMcsMap);
        const uint8_t rxSs1 = intersectVhtMcsCode(localSs1, apVhtTxMcsMap);
        out.vhtTxMcsMap = static_cast<uint16_t>(0xfffcU | txSs1);
        out.vhtRxMcsMap = static_cast<uint16_t>(0xfffcU | rxSs1);

        const uint8_t bestCode = (rxSs1 < txSs1) ? rxSs1 : txSs1;
        out.maxMcs = (bestCode == 2U) ? (out.bwMHz == 20U ? 8U : 9U)
                                      : ((bestCode == 1U) ? 8U : 7U);
        out.isSgi = use80 ? sgi80 : htSgi;
        out.phyMode = use80 ? kWmiPhyMode11AcVht80
                            : (use40 ? kWmiPhyMode11AcVht40 : kWmiPhyMode11AcVht20);

        static constexpr uint16_t kVht20Lgi[10] = {7, 13, 20, 26, 39, 52, 59, 65, 78, 78};
        static constexpr uint16_t kVht20Sgi[10] = {7, 14, 22, 29, 43, 58, 65, 72, 87, 87};
        static constexpr uint16_t kVht40Lgi[10] = {14, 27, 41, 54, 81, 108, 122, 135, 162, 180};
        static constexpr uint16_t kVht40Sgi[10] = {15, 30, 45, 60, 90, 120, 135, 150, 180, 200};
        static constexpr uint16_t kVht80Lgi[10] = {29, 59, 88, 117, 176, 234, 263, 293, 351, 390};
        static constexpr uint16_t kVht80Sgi[10] = {33, 65, 98, 130, 195, 260, 293, 325, 390, 433};
        const uint16_t *table = use80
            ? (out.isSgi ? kVht80Sgi : kVht80Lgi)
            : (use40 ? (out.isSgi ? kVht40Sgi : kVht40Lgi)
                     : (out.isSgi ? kVht20Sgi : kVht20Lgi));
        out.linkRateMbps = table[out.maxMcs <= 9U ? out.maxMcs : 9U];
    } else {
        out.isSgi = htSgi;
        out.phyMode = vdev.fiveGHz
            ? (use40 ? kWmiPhyMode11NaHt40 : kWmiPhyMode11NaHt20)
            : (use40 ? kWmiPhyMode11NgHt40 : kWmiPhyMode11NgHt20);

        static constexpr uint16_t kHt20Lgi[8] = {7, 13, 20, 26, 39, 52, 59, 65};
        static constexpr uint16_t kHt20Sgi[8] = {7, 14, 22, 29, 43, 58, 65, 72};
        static constexpr uint16_t kHt40Lgi[8] = {14, 27, 41, 54, 81, 108, 122, 135};
        static constexpr uint16_t kHt40Sgi[8] = {15, 30, 45, 60, 90, 120, 135, 150};
        const uint16_t *table = use40
            ? (out.isSgi ? kHt40Sgi : kHt40Lgi)
            : (out.isSgi ? kHt20Sgi : kHt20Lgi);
        out.linkRateMbps = table[out.maxMcs & 7U];
    }

    if (out.isSgi) out.rateCaps |= kWmiRcSgiFlag;
    if (stbc) {
        out.peerFlags |= kWmiPeerStbc;
        out.rateCaps |= kWmiRcTxStbcFlag;
    }
    return out;
}

inline PeerHtConfig negotiatePeerHt(uint32_t hwHtCaps, uint16_t localHtCapInfo,
                                    bool vdevAllowHt, uint32_t vdevChWidth,
                                    bool wpa2, bool apHasWmm, bool apHasHt,
                                    uint16_t apHtCapInfo, uint8_t apAmpduParams,
                                    uint8_t apMcsRxMask0)
{
    VdevChannelConfig vdev = {};
    vdev.allowHt = vdevAllowHt;
    vdev.chWidth = vdevChWidth;
    vdev.localHtCapInfo = localHtCapInfo;
    return negotiatePeerConfig(vdev, hwHtCaps, wpa2, apHasWmm, apHasHt,
                               apHtCapInfo, apAmpduParams, apMcsRxMask0);
}

} // namespace QCAJoinDiag

#endif
