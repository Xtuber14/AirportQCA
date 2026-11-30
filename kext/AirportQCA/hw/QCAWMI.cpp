//
//  QCAWMI.cpp
//  AirportQCA - Qualcomm Atheros QCA9377 Native macOS Driver
//

#include "QCAWMI.hpp"
#include <kern/clock.h>
#include "QCAPCIDevice.hpp"
#include "QCAHTC.hpp"
#include "QCAScanChannels.hpp"
#if QCA_NATIVE_JOIN_TEST
#include "QCAHTT.hpp"
#include "QCAEapolM1.hpp"
#include "QCAFrameConvert.hpp"
#include "QCAKernelCrypto.hpp"
#include "QCAWpa2KeyWire.hpp"
#endif
#if QCA_ACTIVE_SCAN_TEST
#include "QCARegulatory.hpp"
#endif

namespace {
static const u16 TAG_ARRAY_STRUCT = 18;
static const u16 TAG_ARRAY_UINT32 = 16;
static const u16 TAG_ARRAY_BYTE = 17;
static const u16 TAG_ARRAY_FIXED_STRUCT = 19;
static const u16 TAG_STRUCT_SERVICE_READY = 32;
static const u16 TAG_STRUCT_HAL_REG_CAPABILITIES = 33;
static const u16 TAG_STRUCT_READY = 35;
static const u16 TAG_STRUCT_SCAN_EVENT = 36;
static const u16 TAG_STRUCT_CHANNEL_INFO = 38;
static const u16 TAG_STRUCT_INIT = 74;
static const u16 TAG_STRUCT_RESOURCE_CONFIG = 75;
static const u16 TAG_STRUCT_HOST_MEM_REQ = 34;
static const u16 TAG_STRUCT_HOST_MEM_CHUNK = 76;
static const u16 TAG_STRUCT_START_SCAN = 77;
static const u16 TAG_STRUCT_STOP_SCAN = 78;
#if QCA_PASSIVE_SCAN_TEST || QCA_ACTIVE_SCAN_TEST
static const u16 TAG_STRUCT_SCAN_CHAN_LIST = 79;
static const u32 WMI_SCAN_CHAN_LIST_CMDID = 0x3003;
static const u32 WMI_SCAN_FLAG_PASSIVE = 1U << 0;
static const u32 WMI_CHAN_FLAG_PASSIVE = 1U << 7;
static const u32 WMI_MODE_11A = 0;
static const u32 WMI_MODE_11G = 1;
#endif
static const u16 TAG_STRUCT_CHANNEL = 80;
#if QCA_ACTIVE_SCAN_TEST
static const u16 TAG_STRUCT_PDEV_SET_REGDOMAIN = 81;
#endif
#if QCA_ATH10K_RADIO_TEST
static const u16 TAG_STRUCT_PDEV_SET_PARAM = 82;
static const u32 WMI_PDEV_PARAM_TX_CHAIN_MASK = 1;
static const u32 WMI_PDEV_PARAM_RX_CHAIN_MASK = 2;
#endif
#if QCA_ATH10K_PASSIVE_TEST
static const u32 WMI_PDEV_PARAM_TXPOWER_LIMIT_2G = 3;
static const u32 WMI_PDEV_PARAM_TXPOWER_LIMIT_5G = 4;
#endif
static const u16 TAG_STRUCT_VDEV_CREATE = 86;
static const u16 TAG_STRUCT_VDEV_DELETE = 87;
static const u16 TAG_STRUCT_VDEV_START = 88;
static const u16 TAG_STRUCT_VDEV_UP = 92;
static const u16 TAG_STRUCT_VDEV_STOP = 93;
static const u16 TAG_STRUCT_PEER_CREATE = 97;
#if QCA_NATIVE_JOIN_TEST
static const u16 TAG_STRUCT_VDEV_SET_PARAM = 95;
static const u16 TAG_STRUCT_PEER_DELETE = 98;
static const u16 TAG_STRUCT_VDEV_DOWN = 94;
static const u16 TAG_STRUCT_STA_PS_MODE = 108;
static const u16 TAG_STRUCT_STA_PS_PARAM = 109;
static const u16 TAG_STRUCT_TX_PAUSE_EVENT = 230;
static const u32 WMI_EVENT_TX_PAUSE = 0x4005;
static const u32 WMI_EVENT_VDEV_STOPPED = 0x5002;
static const u16 TAG_STRUCT_VDEV_STOPPED = 41;
static const u32 WMI_EVENT_INSTALL_KEY_COMPLETE = 0x5003;
static const u32 WMI_EVENT_VDEV_DELETE_RESPONSE = 0x5006;
static constexpr u8 kPrivateStationVdev = 1;
static const u32 WMI_EVENT_PEER_DELETE_RESPONSE = 0x6007;
static const u16 TAG_STRUCT_PEER_DELETE_RESPONSE = 451;
static const u32 WMI_TLV_SVC_BURST = 37;
static const u32 WMI_TLV_SVC_SYNC_DELETE_CMDS = 92;
static const u32 WMI_PDEV_PARAM_DYNAMIC_BW = 10;
static const u32 WMI_PDEV_PARAM_PMF_QOS = 34;
static const u32 WMI_PDEV_PARAM_ARP_AC_OVERRIDE = 35;
static const u32 WMI_PDEV_PARAM_ANI_ENABLE = 37;
static const u32 WMI_PDEV_PARAM_IDLE_PS_CONFIG = 44;
static const u32 WMI_PDEV_PARAM_BURST_ENABLE = 48;
static const u32 WMI_VDEV_PARAM_NSS = 34;
static const u32 WMI_PEER_DUMMY_VAR = 0xff;
static const u32 WMI_STA_PS_MODE_DISABLED = 0;
static const u32 WMI_STA_PS_MODE_ENABLED = 1;
static const u32 WMI_STA_PS_PARAM_RX_WAKE_POLICY = 0;
static const u32 WMI_STA_PS_PARAM_TX_WAKE_THRESHOLD = 1;
static const u32 WMI_STA_PS_PARAM_PSPOLL_COUNT = 2;
static const u32 WMI_STA_PS_PARAM_INACTIVITY_TIME = 3;
static const u32 WMI_STA_PS_PARAM_UAPSD = 4;
#endif
static const u16 TAG_STRUCT_PEER_ASSOC = 101;
static const u16 TAG_STRUCT_VHT_RATE_SET = 102;
static const u16 TAG_STRUCT_INSTALL_KEY = 96;
static const u16 TAG_STRUCT_ECHO_EVENT = 54;
static const u16 TAG_STRUCT_ECHO_CMD = 149;
static const u32 WMI_ECHO_ID = 0x1d001; /* Same wire ID for command and event. */
/* ath10k enum ath10k_hw_txrx_mode: RAW=0, NATIVE_WIFI=1, ETHERNET=2. */
static const u32 WMI_RX_DECAP_NATIVE_WIFI = 1;
static const u16 WMI_EVENT_SERVICE_READY = 1;
static const u16 WMI_EVENT_READY = 2;
static const u32 WMI_EVENT_SCAN = 0x3001;
static const u32 WMI_EVENT_CHANNEL_INFO = 0x4002;
static const u32 WMI_CHAN_INFO_FLAG_COMPLETE = 1U << 0;
static const u32 WMI_EVENT_MGMT_RX = 0x7001;
static const u32 WMI_EVENT_VDEV_START_RESPONSE = 0x5001;
static const u16 TAG_STRUCT_VDEV_START_RESPONSE = 40;
static const u16 TAG_STRUCT_MGMT_RX_HEADER = 44;
static const u32 WMI_RX_STATUS_ERR_CRC = 0x01;
static const u32 WMI_RX_STATUS_ERR_DECRYPT = 0x08;
static const u32 WMI_RX_STATUS_ERR_KEY_CACHE_MISS = 0x20;
static const u32 WMI_SCAN_EVENT_COMPLETED = 1U << 1;
static const u32 WMI_SCAN_EVENT_FOREIGN_CHANNEL = 1U << 3;
static const u32 WMI_SCAN_EVENT_START_FAILED = 1U << 6;
static constexpr u32 kScanRequestor = 0xa001;
static const u32 WMI_SCAN_CHAN_STAT_EVENT = 1U << 4;
static const u32 WMI_SCAN_FILTER_PROBE_REQ = 1U << 5;
static const u32 WMI_TLV_ABI_VER0 = 0x01000000;
static const u32 WMI_TLV_ABI_VER1 = 53;
static const u32 WMI_TLV_ABI_NS0 = 0x5F414351;
static const u32 WMI_TLV_ABI_NS1 = 0x00004C4D;
static const u32 WMI_TLV_ABI_NS2 = 0;
static const u32 WMI_TLV_ABI_NS3 = 0;
static const u32 WMI_TLV_SVC_RX_FULL_REORDER = 65;
// Ath10kMac clamps QCA9377 to its single hardware chain.
static const u32 WMI_TLV_INIT_CHAIN_MASK = QCA_ATH10K_RADIO_TEST ? 0x1 : 0x7;

/* Upstream struct wmi_tlv has len first, tag second (wmi-tlv.h:1640). */
struct __attribute__((packed)) WmiTlvHeader { __le16 len; __le16 tag; };
static u32 readLE32(const u8 *p);

static bool wmiServiceEnabled(const u8 *bitmap, u32 length, u32 service)
{
    // Firmware uses the low four bits of each word for the base services.
    // Extended services occupy the remaining 28 bits of those same words.
    const bool extended = service >= length;
    const u32 index = extended ? service - length : service;
    const u32 bitsPerWord = extended ? 28 : 4;
    const u32 word = index / bitsPerWord;
    const u32 bit = index % bitsPerWord + (extended ? 4 : 0);
    return word < length / sizeof(__le32) &&
           (readLE32(bitmap + word * sizeof(__le32)) & (1U << bit));
}

struct ChannelInfo {
    u32 frequency, flags, busyCycles, cycles, rxFrames;
};

static bool readChannelInfo(const u8 *payload, u32 length, ChannelInfo &info)
{
    while (length >= sizeof(WmiTlvHeader)) {
        WmiTlvHeader tlv;
        memcpy(&tlv, payload, sizeof(tlv));
        payload += sizeof(tlv);
        length -= sizeof(tlv);
        const u16 size = le16_to_cpu(tlv.len);
        if (size > length) return false;
        if (le16_to_cpu(tlv.tag) == TAG_STRUCT_CHANNEL_INFO && size >= 6 * sizeof(__le32)) {
            if (readLE32(payload) != 0) return false;
            info.frequency = readLE32(payload + 4);
            info.flags = readLE32(payload + 8);
            info.busyCycles = readLE32(payload + 16);
            info.cycles = readLE32(payload + 20);
            if (size >= 9 * sizeof(__le32)) info.rxFrames = readLE32(payload + 32);
            return true;
        }
        payload += size;
        length -= size;
    }
    return false;
}

struct HeapBuffer {
    u8 *data;
    u32 size;
    explicit HeapBuffer(u32 bytes)
        : data(static_cast<u8 *>(IOMalloc(bytes))), size(bytes) {}
    ~HeapBuffer() {
        if (data) IOFree(data, size);
    }
    HeapBuffer(const HeapBuffer &) = delete;
    HeapBuffer &operator=(const HeapBuffer &) = delete;
};

struct __attribute__((packed)) WmiMgmtRxHeader {
    __le32 channel, snr, rate, phyMode, frameLength, status, rssi[4];
};
struct PendingScanBeacon {
    u32 channel, snr, frameLength;
    u8 frame[0];
};

static bool readManagementEvent(const u8 *event, u32 eventLength, const u8 *&frame,
                                u32 &length, u32 &channel, u32 &snr)
{
    if (!event || eventLength < sizeof(__le32) ||
        (readLE32(event) & 0x00ffffff) != WMI_EVENT_MGMT_RX) return false;

    const WmiMgmtRxHeader *rx = nullptr;
    u32 rxLength = 0;
    frame = nullptr;
    u32 frameTlvLength = 0;
    u32 offset = sizeof(__le32);
    while (offset + sizeof(WmiTlvHeader) <= eventLength) {
        WmiTlvHeader tlv;
        memcpy(&tlv, event + offset, sizeof(tlv));
        offset += sizeof(tlv);
        const u16 tag = le16_to_cpu(tlv.tag);
        const u16 tlvLength = le16_to_cpu(tlv.len);
        if (tlvLength > eventLength - offset) return false;
        if (tag == TAG_STRUCT_MGMT_RX_HEADER && tlvLength >= sizeof(WmiMgmtRxHeader)) {
            rx = reinterpret_cast<const WmiMgmtRxHeader *>(event + offset);
            rxLength = tlvLength;
        } else if (tag == TAG_ARRAY_BYTE) {
            frame = event + offset;
            frameTlvLength = tlvLength;
        }
        offset += tlvLength;
    }
    if (!rx || !frame) return false;

    length = le32_to_cpu(rx->frameLength);
    const u32 status = le32_to_cpu(rx->status);
    channel = le32_to_cpu(rx->channel);
    if (channel == 0 && rxLength >= 56) {
        channel = readLE32(reinterpret_cast<const u8 *>(rx) + 52);
    }
    snr = le32_to_cpu(rx->snr);
    if (!length || length > frameTlvLength || length > 2048 ||
        (status & (WMI_RX_STATUS_ERR_CRC | WMI_RX_STATUS_ERR_DECRYPT |
                   WMI_RX_STATUS_ERR_KEY_CACHE_MISS))) return false;

    return true;
}

static PendingScanBeacon *copyBeaconFromMgmtEvent(const u8 *event, u32 eventLength)
{
    const u8 *frame = nullptr;
    u32 length = 0, channel = 0, snr = 0;
    if (!readManagementEvent(event, eventLength, frame, length, channel, snr)) return nullptr;

    const u8 *fc = frame;
    if (length < 2) return nullptr;
    const u16 frameControl = (u16)((u16)fc[0] | ((u16)fc[1] << 8));
    const u16 subtype = frameControl & 0x00f0;
    if ((frameControl & 0x000c) != 0 || (subtype != 0x0080 && subtype != 0x0050))
        return nullptr;

    auto copy = static_cast<PendingScanBeacon *>(IOMalloc(sizeof(PendingScanBeacon) + length));
    if (!copy) return nullptr;
    copy->channel = channel;
    copy->snr = snr;
    copy->frameLength = length;
    memcpy(copy->frame, frame, length);
    return copy;
}

struct ScanEvent {
    u32 type, reason, frequency, requestor, id, vdev;
};

static bool readScanEvent(const u8 *event, u32 length, ScanEvent &scan)
{
    if (length < sizeof(__le32)) return false;
    u32 offset = sizeof(__le32);
    while (offset + sizeof(WmiTlvHeader) <= length) {
        WmiTlvHeader header;
        memcpy(&header, event + offset, sizeof(header));
        offset += sizeof(header);
        const u16 tlvLength = le16_to_cpu(header.len);
        if (tlvLength > length - offset) return false;
        if (le16_to_cpu(header.tag) == TAG_STRUCT_SCAN_EVENT && tlvLength >= 24) {
            const u8 *fields = event + offset;
            scan = {readLE32(fields), readLE32(fields + 4), readLE32(fields + 8),
                    readLE32(fields + 12), readLE32(fields + 16), readLE32(fields + 20)};
            return true;
        }
        offset += tlvLength;
    }
    return false;
}
struct __attribute__((packed)) WmiAbiVersion {
    __le32 ver0, ver1, ns0, ns1, ns2, ns3;
};
struct __attribute__((packed)) WmiServiceReady {
    __le32 build;
    WmiAbiVersion abi;
    __le32 phyCaps, maxFrag, rfChains, htCaps, vhtCaps, vhtMcs;
    __le32 minTxPower, maxTxPower, sysCaps, minPktSize, maxBeaconIe;
    __le32 numMemReqs;
};
struct __attribute__((packed)) WmiHostMemReq {
    __le32 reqId, unitSize, unitInfo, numUnits;
};
struct __attribute__((packed)) WmiHostMemChunk {
    __le32 reqId, addressLow, size, addressHigh;
};
struct __attribute__((packed)) WmiMacAddress { u8 address[6]; u8 padding[2]; };
struct __attribute__((packed)) WmiVdevCreate { __le32 id, type, subtype; WmiMacAddress mac; };
struct __attribute__((packed)) WmiVdevStop { __le32 id; };
struct __attribute__((packed)) WmiVdevUp { __le32 id, associationId; WmiMacAddress bssid; };
struct __attribute__((packed)) WmiPeerCreate { __le32 vdevId; WmiMacAddress mac; __le32 type; };
struct __attribute__((packed)) WmiPeerAssoc {
    WmiMacAddress mac;
    __le32 vdevId, newAssociation, associationId, flags, caps, listenInterval;
    __le32 htCaps, maxMpdu, mpduDensity, rateCaps, nss, vhtCaps, phyMode;
    __le32 htInfo[2], numLegacyRates, numHtRates;
};
static_assert(sizeof(WmiPeerAssoc) == 76, "WMI peer association layout");
struct __attribute__((packed)) WmiVhtRates { __le32 rxMaxRate, rxMcsSet, txMaxRate, txMcsSet; };
struct __attribute__((packed)) WmiKeySequence { __le32 low, high; };
struct __attribute__((packed)) WmiInstallKey {
    __le32 vdevId;
    WmiMacAddress peer;
    __le32 index, flags, cipher;
    WmiKeySequence rsc, globalRsc, tsc;
    u8 wpiRsc[16], wpiTsc[16];
    __le32 keyLength, txMicLength, rxMicLength;
};
struct __attribute__((packed)) WmiSSID { __le32 length; u8 bytes[32]; };
struct __attribute__((packed)) WmiChannel {
    __le32 frequency, center1, center2, flags, regInfo0, regInfo1;
};
struct __attribute__((packed)) WmiVdevStart {
    __le32 vdevId, requestorId, beaconInterval, dtimPeriod, flags;
    WmiSSID ssid;
    __le32 beaconRate, beaconPower, noaCount, disableHwAck;
};
struct __attribute__((packed)) WmiScanCommon {
    __le32 scanId, requestorId, vdevId, priority, notifyEvents;
    __le32 activeDwell, passiveDwell, minRest, maxRest, repeatProbe;
    __le32 probeSpacing, idleTime, maxScanTime, probeDelay, scanFlags;
};
struct __attribute__((packed)) WmiStartScan {
    WmiScanCommon common;
    __le32 burstDuration, numChannels, numBssids, numSsids, ieLength, numProbes;
    WmiMacAddress mac, mask;
};
static_assert(sizeof(WmiStartScan) == 100, "ath10k WMI-TLV scan ABI mismatch");
struct __attribute__((packed)) WmiInitCommand {
    WmiAbiVersion abi;
    __le32 numChunks;
};
struct __attribute__((packed)) WmiReadyEvent {
    WmiAbiVersion abi;
    u8 mac[6];
    u8 pad[2];
    __le32 status;
};
struct __attribute__((packed)) WmiResourceConfig {
    __le32 numVdevs, numPeers, numOffloadPeers, numOffloadReorder, numPeerKeys, numTids;
    __le32 astSkid, txChainMask, rxChainMask, rxTimeout[4], rxDecap;
    __le32 scanPending, bmissVdevs, roamVdevs, roamProfiles;
    __le32 multicastGroups, multicastElems, multicastMode, txLogSize, wdsEntries;
    __le32 dmaBurst, aggregateDelimiter, skipDefragCheck, vowConfig, gtkVdevs;
    __le32 msduDesc, maxFragEntries, tdlsVdevs, tdlsEntries, beaconVdevs;
    __le32 multicastFilters, wowFilters, keepAlivePatterns, keepAliveSize;
    __le32 tdlsSleepSta, tdlsBufferSta, wmiSeparate, ocbVdevs, ocbChannels, ocbSchedules, hostCaps;
};
static_assert(sizeof(WmiResourceConfig) == 176, "ath10k WMI-TLV resource ABI mismatch");
static_assert(offsetof(WmiServiceReady, numMemReqs) == 72, "ath10k service-ready ABI mismatch");

static u32 readLE32(const u8 *p) {
    return (u32)p[0] | ((u32)p[1] << 8) | ((u32)p[2] << 16) | ((u32)p[3] << 24);
}
static void appendTlv(u8 *dst, u32 *offset, u16 tag, const void *data, u16 len) {
    WmiTlvHeader h;
    h.len = cpu_to_le16(len);
    h.tag = cpu_to_le16(tag);
    memcpy(dst + *offset, &h, sizeof(h));
    *offset += sizeof(h);
    if (len) memcpy(dst + *offset, data, len);
    *offset += len;
}
}

QCAWMI::QCAWMI(QCAPCIDevice *pci)
    : fPci(pci), fEndpoint(ATH10K_HTC_EP_1), fRxFullReorder(false),
      fEepromRegDomain(UINT32_MAX), fActiveScanConfigured(false),
      fMemChunkCount(0), fEventLock(IOLockAlloc()),
      fMgmtRxCount(0), fScanEventCount(0), fChanInfoCount(0), fChanPeakRxFrames(0)
{
    memset(fMemChunks, 0, sizeof(fMemChunks));
    memset(fMemReqIds, 0, sizeof(fMemReqIds));
}

QCAWMI::~QCAWMI() {
#if QCA_NATIVE_JOIN_TEST
    QCAWpa2::wipe(fJoin.pmk, sizeof(fJoin.pmk));
    QCAWpa2::wipe(fJoin.earlyM1, sizeof(fJoin.earlyM1));
    QCAWpa2::wipe(fJoin.pendingEapol, sizeof(fJoin.pendingEapol));
    QCAWpa2::wipe(fJoin.rekeyM2, sizeof(fJoin.rekeyM2));
    fHandshake.clear();
    fWpaKeys.clear();
#endif
    for (u32 i = 0; i < fMemChunkCount; ++i) {
        fMemChunks[i]->complete();
        fMemChunks[i]->release();
    }
    if (fEventLock) {
        IOLockFree(fEventLock);
        fEventLock = nullptr;
    }
}

bool QCAWMI::init()
{
    qca_info("Initializing WMI-TLV control plane");
#if QCA_NATIVE_JOIN_TEST
    fPci->setDiagStr("QCAJoinBuild", "tahoe-native-mlme-v18");
    fPci->setDiagProp("QCAWmiTxPauseCount", 0);
    fPci->setDiagProp("QCAWmiTxPauseStops", 0);
    fPci->setDiagProp("QCAWmiTxPauseWakes", 0);
    fPci->setDiagProp("QCAWmiTxPausedMask", 0);
    fPci->setDiagProp("QCAJoinAttempts", 0);
    fPci->setDiagStr("QCAJoinTrace", "");
    fPci->setDiagStr("QCAJoinFirstTrace", "");
    fPci->setDiagStr("QCAJoinHandshakeTrace", "");
    fPci->setDiagStr("QCAJoinHandshakeOutcome", "none");
    fPci->setDiagProp("QCAWmiKeyCompleteCount", 0);
    fPci->setDiagProp("QCAWmiOtherEvents", 0);
#endif
    fPci->setDiagProp("QCAMgmtRxCount", 0);
    fPci->setDiagProp("QCAScanNoChannelOverlap", 0);
    fPci->setDiagProp("QCAChanInfoCount", 0);
    fPci->setDiagProp("QCAChanPeakRxFrames", 0);
    return fEventLock != nullptr;
}

int QCAWMI::sendWmiCmd(u32 cmdId, const void *payload, u32 len)
{
    if (len > 4096) return -1;
    HeapBuffer buf(len + 4);
    if (!buf.data) return -1;

    __le32 *hdr = (__le32 *)buf.data;
    hdr[0] = cpu_to_le32(cmdId);
    if (payload && len > 0) {
        memcpy(buf.data + 4, payload, len);
    }

    QCAHTC *htc = fPci->getHTC();
    if (!htc) return -1;
    return htc->send(fEndpoint, buf.data, len + sizeof(*hdr));
}

int QCAWMI::receiveEvent(u32 expectedEvent, void *payload, u32 *length)
{
    if (!fEventLock) return -1;
    IOLockLock(fEventLock);
    const int result = receiveEventLocked(expectedEvent, payload, length);
    const bool complete = fScanCompletionPending;
    const IOReturn status = fPendingScanStatus;
    fScanCompletionPending = false;
    IOLockUnlock(fEventLock);
    if (complete) fPci->notifyScanComplete(status);
    return result;
}

int QCAWMI::receiveEventLocked(u32 expectedEvent, void *payload, u32 *length)
{
    QCAHTC *htc = fPci->getHTC();
    if (!htc || !payload || !length || *length < sizeof(__le32)) return -1;
    HeapBuffer eventBuf(HTC_FRAME_MAX);
    if (!eventBuf.data) return -1;
    int timeout = 5000;
    while (timeout-- > 0) {
        u32 eventLength = eventBuf.size;
        if (htc->recv(fEndpoint, eventBuf.data, &eventLength) == 0) {
            if (eventLength < sizeof(__le32)) return -1;
            u32 eventId = readLE32(eventBuf.data) & 0x00ffffff;
            if (eventId != expectedEvent) {
                ScanEvent scan = {};
                if (eventId == WMI_EVENT_SCAN && readScanEvent(eventBuf.data, eventLength, scan) &&
                    finishScanEvent(scan.type, scan.reason, scan.requestor, scan.id, scan.vdev, fPendingScanStatus)) {
                    fScanCompletionPending = true;
                }
                qca_warn("Ignoring WMI event 0x%x while waiting for 0x%x", eventId, expectedEvent);
            } else {
                u32 dataLength = eventLength - sizeof(__le32);
                if (dataLength > *length) return -1;
                memcpy(payload, eventBuf.data + sizeof(__le32), dataLength);
                *length = dataLength;
                return 0;
            }
        } else {
            qca_mdelay(1);
        }
    }
    return -1;
}

void QCAWMI::recordScanDuration(uint64_t now)
{
    uint64_t nanoseconds;
    absolutetime_to_nanoseconds(now - fScanStarted, &nanoseconds);
    fPci->setDiagProp("QCAScanElapsedMs", static_cast<u32>(nanoseconds / 1000000));
    fPci->setDiagProp("QCAScanCompletedChannels", fScanChannelCount);
}

bool QCAWMI::finishScanEvent(u32 type, u32 reason, u32 requestor, u32 scanId, u32 vdev, IOReturn &status)
{
    if (!fScanId || scanId != fScanId || requestor != kScanRequestor || vdev != fScanVdevId ||
        !(type & (WMI_SCAN_EVENT_COMPLETED | WMI_SCAN_EVENT_START_FAILED)))
        return false;

    status = kIOReturnSuccess;
    if (fScanAbortRequested || reason == 1) status = kIOReturnAborted;
    else if (reason != 0 || (type & WMI_SCAN_EVENT_START_FAILED)) status = kIOReturnIOError;
    uint64_t now;
    clock_get_uptime(&now);
    recordScanDuration(now);
    fScanId = 0;
    fScanVdevId = 0;
    fScanAbortRequested = false;
#if QCA_NATIVE_JOIN_TEST
    fScanStateUnconfirmed = false;
#endif
    return true;
}

void QCAWMI::pollEvents()
{
    QCAHTC *htc = fPci->getHTC();
    if (!htc || !fEventLock) return;
    HeapBuffer eventBuf(HTC_FRAME_MAX);
    if (!eventBuf.data) return;

    bool more = true;
    u32 totalProcessed = 0;
    while (more && totalProcessed < 128) {
        bool scanComplete = false;
        IOReturn scanStatus = kIOReturnSuccess;
        u32 lastScanEvent = 0;
        u32 lastScanReason = 0;
        u32 lastForeignFrequency = 0;
        bool haveScanEvent = false;
        bool haveMgmtEvent = false;
        bool haveChanInfo = false;
#if QCA_NATIVE_JOIN_TEST
        bool haveTxPause = false;
        u32 lastTxPauseId = 0, lastTxPauseAction = 0;
        u32 lastTxPauseVdevMap = 0, lastTxPausePeerId = 0, lastTxPauseTidMap = 0;
        bool haveKeyComplete = false;
        u32 keyCompleteCount = 0;
        bool haveOtherEvent = false;
        u32 lastOtherEvent = 0;
#endif
        ChannelInfo lastCompletedChannel = {};
        PendingScanBeacon *beacons[16] = {};
        u32 beaconCount = 0;

        IOLockLock(fEventLock);
        for (u32 count = 0; count < 16; ++count) {
            u32 eventLength = eventBuf.size;
            if (htc->recv(fEndpoint, eventBuf.data, &eventLength) != 0) {
                more = false;
                break;
            }
            ++totalProcessed;
            if (eventLength < sizeof(__le32)) continue;

            const u8 *event = eventBuf.data;
            const u32 eventId = readLE32(event) & 0x00ffffff;
#if QCA_NATIVE_JOIN_TEST
            processJoinEvent(eventId, event, eventLength);
#endif
            if (eventId == WMI_EVENT_CHANNEL_INFO) {
                ChannelInfo info = {};
                if (readChannelInfo(event + sizeof(__le32), eventLength - sizeof(__le32), info)) {
                    ++fChanInfoCount;
                    if (info.rxFrames > fChanPeakRxFrames) fChanPeakRxFrames = info.rxFrames;
                    if (info.flags & WMI_CHAN_INFO_FLAG_COMPLETE) lastCompletedChannel = info;
                    haveChanInfo = true;
                }
                continue;
            }
            if (eventId == WMI_EVENT_MGMT_RX) {
                ++fMgmtRxCount;
                haveMgmtEvent = true;
                PendingScanBeacon *beacon = copyBeaconFromMgmtEvent(event, eventLength);
                if (beacon) {
#if QCA_NATIVE_JOIN_TEST
                    rememberScanSecurity(beacon->frame, beacon->frameLength, beacon->channel);
#endif
                    beacons[beaconCount++] = beacon;
                }
                if (beaconCount >= sizeof(beacons) / sizeof(beacons[0])) {
                    break;
                }
                continue;
            }
#if QCA_NATIVE_JOIN_TEST
            if (eventId == WMI_EVENT_TX_PAUSE) {
                const u8 *pause = nullptr;
                for (u32 off = sizeof(__le32); off + sizeof(WmiTlvHeader) <= eventLength;) {
                    WmiTlvHeader hdr;
                    memcpy(&hdr, event + off, sizeof(hdr));
                    off += sizeof(hdr);
                    const u16 sz = le16_to_cpu(hdr.len);
                    if (sz > eventLength - off) break;
                    if (le16_to_cpu(hdr.tag) == TAG_STRUCT_TX_PAUSE_EVENT && sz >= 20) {
                        pause = event + off;
                        break;
                    }
                    off += sz;
                }
                if (pause) {
                    ++fWmiTxPauseCount;
                    haveTxPause = true;
                    lastTxPauseId = readLE32(pause);
                    lastTxPauseAction = readLE32(pause + 4);
                    if (lastTxPauseAction == 0) {
                        ++fWmiTxPauseStops;
                    } else {
                        ++fWmiTxPauseWakes;
                    }
                    lastTxPauseVdevMap = readLE32(pause + 8);
                    lastTxPausePeerId = readLE32(pause + 12);
                    lastTxPauseTidMap = readLE32(pause + 16);
                    fTxPause.applyEvent(lastTxPauseAction, lastTxPauseVdevMap);
                    if (fJoin.stage != JoinStage::Idle && fJoin.stage != JoinStage::ResetRequired) {
                        QCAJoinDiag::Token<> t;
                        t.str(lastTxPauseAction == 0 ? "p0:" : "p1:")
                            .hex(lastTxPauseId).ch(':').hex(lastTxPauseVdevMap);
                        appendJoinTrace(t.text);
                    }
                }
                continue;
            }
            if (eventId == WMI_EVENT_INSTALL_KEY_COMPLETE) {
                keyCompleteCount = ++fWmiKeyCompleteCount;
                haveKeyComplete = true;
                if (fJoin.stage != JoinStage::Idle && fJoin.stage != JoinStage::ResetRequired) {
                    appendJoinTrace("kc");
                }
                continue;
            }
#endif
            if (eventId != WMI_EVENT_SCAN) {
#if QCA_NATIVE_JOIN_TEST
                if (eventId != WMI_ECHO_ID &&
                    eventId != WMI_EVENT_VDEV_START_RESPONSE &&
                    eventId != WMI_EVENT_VDEV_STOPPED &&
                    eventId != WMI_EVENT_VDEV_DELETE_RESPONSE &&
                    eventId != WMI_EVENT_PEER_DELETE_RESPONSE) {
                    ++fWmiOtherEventCount;
                    haveOtherEvent = true;
                    lastOtherEvent = eventId;
                }
#endif
                continue;
            }

            ++fScanEventCount;
            ScanEvent scan = {};
            if (readScanEvent(event, eventLength, scan)) {
                haveScanEvent = true;
                lastScanEvent = scan.type;
                if (scan.type & WMI_SCAN_EVENT_FOREIGN_CHANNEL) lastForeignFrequency = scan.frequency;
                if (finishScanEvent(scan.type, scan.reason, scan.requestor, scan.id, scan.vdev, scanStatus)) {
                    scanComplete = true;
                    lastScanReason = scan.reason;
                    break; // Deliver this scan's beacons before its terminal notification.
                }
            }
        }
        uint64_t now;
        clock_get_uptime(&now);
        if (!more && fScanId && now >= fScanDeadline) {
            scanComplete = true;
            scanStatus = fScanAbortRequested ? kIOReturnAborted : kIOReturnTimeout;
            recordScanDuration(now);
            fScanId = 0;
            fScanVdevId = 0;
            fScanAbortRequested = false;
            lastScanReason = UINT32_MAX; // Host timeout, no matching firmware terminal event.
#if QCA_NATIVE_JOIN_TEST
            fScanStateUnconfirmed = true;
#endif
        }
#if QCA_NATIVE_JOIN_TEST
        serviceStationJoin();
        const JoinNotifications notify = takeJoinNotificationsLocked();
        const u32 txPauseCount = fWmiTxPauseCount;
        const u32 txPauseStops = fWmiTxPauseStops;
        const u32 txPauseWakes = fWmiTxPauseWakes;
        const u32 txPausedMask = fTxPause.pausedVdevMask;
        const u32 otherEventCount = fWmiOtherEventCount;
#endif
        const u32 mgmtCount = fMgmtRxCount;
        const u32 scanEventCount = fScanEventCount;
        const u32 chanInfoCount = fChanInfoCount;
        const u32 chanPeakRxFrames = fChanPeakRxFrames;
        IOLockUnlock(fEventLock);

        if (haveChanInfo) {
            fPci->setDiagProp("QCAChanInfoCount", chanInfoCount);
            fPci->setDiagProp("QCAChanPeakRxFrames", chanPeakRxFrames);
        }
        if (lastCompletedChannel.frequency) {
            fPci->setDiagProp("QCAChanSurveyMHz", lastCompletedChannel.frequency);
            fPci->setDiagProp("QCAChanSurveyBusyCycles", lastCompletedChannel.busyCycles);
            fPci->setDiagProp("QCAChanSurveyCycles", lastCompletedChannel.cycles);
        }
        if (haveMgmtEvent) {
            fPci->setDiagProp("QCAMgmtRxCount", mgmtCount);
        }
        if (haveScanEvent) {
            fPci->setDiagProp("QCAScanEventCount", scanEventCount);
            fPci->setDiagProp("QCAScanLastEvent", lastScanEvent);
        }
        if (lastForeignFrequency) fPci->setDiagProp("QCAScanForeignMHz", lastForeignFrequency);
        if (scanComplete) fPci->setDiagProp("QCAScanLastReason", lastScanReason);
#if QCA_NATIVE_JOIN_TEST
        if (haveTxPause) {
            fPci->setDiagProp("QCAWmiTxPauseCount", txPauseCount);
            fPci->setDiagProp("QCAWmiTxPauseStops", txPauseStops);
            fPci->setDiagProp("QCAWmiTxPauseWakes", txPauseWakes);
            fPci->setDiagProp("QCAWmiTxPausedMask", txPausedMask);
            fPci->setDiagProp("QCAWmiLastTxPauseId", lastTxPauseId);
            fPci->setDiagProp("QCAWmiLastTxPauseAction", lastTxPauseAction);
            fPci->setDiagProp("QCAWmiLastTxPauseVdevMap", lastTxPauseVdevMap);
            fPci->setDiagProp("QCAWmiLastTxPausePeerId", lastTxPausePeerId);
            fPci->setDiagProp("QCAWmiLastTxPauseTidMap", lastTxPauseTidMap);
        }
        if (haveKeyComplete) {
            fPci->setDiagProp("QCAWmiKeyCompleteCount", keyCompleteCount);
        }
        if (haveOtherEvent) {
            fPci->setDiagProp("QCAWmiOtherEvents", otherEventCount);
            fPci->setDiagProp("QCAWmiLastOtherEvent", lastOtherEvent);
        }
#endif
        for (u32 i = 0; i < beaconCount; ++i) {
            PendingScanBeacon *beacon = beacons[i];
            fPci->reportScanBeacon(beacon->frame, beacon->frameLength,
                                   beacon->channel, beacon->snr);
            IOFree(beacon, sizeof(*beacon) + beacon->frameLength);
        }
        if (scanComplete) fPci->notifyScanComplete(scanStatus);
#if QCA_NATIVE_JOIN_TEST
        dispatchJoinNotifications(notify);
#endif
    }
}

int QCAWMI::waitServiceReady()
{
    HeapBuffer eventBuf(HTC_FRAME_MAX);
    if (!eventBuf.data) return -1;
    const u8 *event = eventBuf.data;
    u32 eventLength = eventBuf.size;
    if (receiveEvent(WMI_EVENT_SERVICE_READY, eventBuf.data, &eventLength) != 0) {
        qca_err("Timed out waiting for WMI_SERVICE_READY");
        return -1;
    }
    bool foundService = false, foundRequests = false, foundSvcBmap = false;
    u32 offset = 0, expectedRequests = 0;
    u32 allocatedRequests = 0;
    fRxFullReorder = false;
#if QCA_NATIVE_JOIN_TEST
    fSynchronousDelete = false;
    fBurstSupported = false;
#endif
    fEepromRegDomain = UINT32_MAX;
    while (offset + sizeof(WmiTlvHeader) <= eventLength) {
        WmiTlvHeader h;
        memcpy(&h, event + offset, sizeof(h));
        offset += sizeof(h);
        u16 tag = le16_to_cpu(h.tag), len = le16_to_cpu(h.len);
        if (len > eventLength - offset) return -1;
        if (tag == TAG_STRUCT_SERVICE_READY) {
            if (len < sizeof(WmiServiceReady)) return -1;
            WmiServiceReady ready;
            memcpy(&ready, event + offset, sizeof(ready));
            fPci->setDiagProp("QCAWmiAbiVer1", le32_to_cpu(ready.abi.ver1));
            /* Upstream ath10k_wmi_tlv_op_pull_svc_rdy_ev checks ver0 and ns0..ns3
               only, allowing firmware minor ver1 updates without ABI rejection. */
            if (le32_to_cpu(ready.abi.ver0) != WMI_TLV_ABI_VER0 ||
                le32_to_cpu(ready.abi.ns0) != WMI_TLV_ABI_NS0 ||
                le32_to_cpu(ready.abi.ns1) != WMI_TLV_ABI_NS1 ||
                le32_to_cpu(ready.abi.ns2) != WMI_TLV_ABI_NS2 ||
                le32_to_cpu(ready.abi.ns3) != WMI_TLV_ABI_NS3) {
                qca_err("WMI_SERVICE_READY ABI mismatch (ver0=0x%x ns0=0x%x ns1=0x%x)",
                        le32_to_cpu(ready.abi.ver0), le32_to_cpu(ready.abi.ns0),
                        le32_to_cpu(ready.abi.ns1));
                return -1;
            }
            fHwPhyCaps = le32_to_cpu(ready.phyCaps);
            fHwRfChains = le32_to_cpu(ready.rfChains);
            fHwHtCaps = le32_to_cpu(ready.htCaps);
            fHwVhtCaps = le32_to_cpu(ready.vhtCaps);
            fHwVhtMcs = le32_to_cpu(ready.vhtMcs);
            fPci->setDiagProp("QCAWmiPhyCaps", fHwPhyCaps);
            fPci->setDiagProp("QCAWmiRfChains", fHwRfChains);
            fPci->setDiagProp("QCAWmiHtCaps", fHwHtCaps);
            fPci->setDiagProp("QCAWmiVhtCaps", fHwVhtCaps);
            fPci->setDiagProp("QCAWmiVhtMcs", fHwVhtMcs);
            const u32 hwMinTxPower = le32_to_cpu(ready.minTxPower);
            const u32 hwMaxTxPower = le32_to_cpu(ready.maxTxPower);
            fTxPowerHalfDbm = QCAJoinDiag::selectTxPowerHalfDbm(hwMaxTxPower);
            fPci->setDiagProp("QCAWmiMinTxPower", hwMinTxPower);
            fPci->setDiagProp("QCAWmiMaxTxPower", hwMaxTxPower);
            expectedRequests = le32_to_cpu(ready.numMemReqs);
            if (expectedRequests > 16) return -1;
            foundService = true;
        } else if (tag == TAG_STRUCT_HAL_REG_CAPABILITIES && len >= 9 * sizeof(__le32)) {
            fEepromRegDomain = readLE32(event + offset);
            fPci->setDiagProp("QCARegDomainEEPROM", fEepromRegDomain);
        } else if (tag == TAG_ARRAY_UINT32 && !foundSvcBmap) {
            foundSvcBmap = true;
            fRxFullReorder = wmiServiceEnabled(event + offset, len, WMI_TLV_SVC_RX_FULL_REORDER);
#if QCA_NATIVE_JOIN_TEST
            fSynchronousDelete = wmiServiceEnabled(event + offset, len, WMI_TLV_SVC_SYNC_DELETE_CMDS);
            fBurstSupported = wmiServiceEnabled(event + offset, len, WMI_TLV_SVC_BURST);
            fPci->setDiagProp("QCAWmiBurstSupported", fBurstSupported ? 1U : 0U);
#endif
            fPci->setDiagProp("QCAWmiSvcMapBytes", len);
        } else if (tag == TAG_ARRAY_STRUCT) {
            u32 sub = 0;
            while (sub + sizeof(WmiTlvHeader) <= len) {
                WmiTlvHeader child;
                memcpy(&child, event + offset + sub, sizeof(child));
                sub += sizeof(child);
                u16 childTag = le16_to_cpu(child.tag), childLen = le16_to_cpu(child.len);
                if (childLen > len - sub) return -1;
                if (childTag == TAG_STRUCT_HOST_MEM_REQ && childLen == sizeof(WmiHostMemReq)) {
                    if (foundRequests || allocatedRequests >= 16) return -1;
                    WmiHostMemReq req;
                    memcpy(&req, event + offset + sub, sizeof(req));
                    u32 units = le32_to_cpu(req.numUnits);
                    u32 flags = le32_to_cpu(req.unitInfo);
                    /* ath10k_wmi_alloc_host_mem for TLV (max_num_peers=33, max_num_vdevs=4):
                       NUM_UNITS_IS_NUM_ACTIVE_PEERS/NUM_PEERS => 34, NUM_VDEVS => 5. */
                    if (flags & ((1U << 2) | (1U << 1))) units = 34;
                    else if (flags & (1U << 0)) units = 5;
                    u32 unitSize = le32_to_cpu(req.unitSize);
                    if (!units || !unitSize || units > 2048 || unitSize > 1024 * 1024 ||
                        units > UINT32_MAX / ((unitSize + 3) & ~3U)) return -1;
                    u32 poolSize = units * ((unitSize + 3) & ~3U);
                    IOBufferMemoryDescriptor *mem = IOBufferMemoryDescriptor::inTaskWithPhysicalMask(
                        kernel_task, kIODirectionInOut | kIOMemoryHostPhysicallyContiguous,
                        poolSize, 0x00000000FFFFFFFFULL);
                    if (!mem || mem->prepare() != kIOReturnSuccess ||
                        mem->getPhysicalAddress() + poolSize > 0x100000000ULL) {
                        if (mem) { mem->complete(); mem->release(); }
                        return -1;
                    }
                    memset(mem->getBytesNoCopy(), 0, poolSize);
                    fMemChunks[fMemChunkCount] = mem;
                    fMemReqIds[allocatedRequests++] = le32_to_cpu(req.reqId);
                    ++fMemChunkCount;
                }
                sub += childLen;
            }
            foundRequests = true;
        }
        offset += len;
    }
    if (!foundService || (expectedRequests && (!foundRequests || allocatedRequests != expectedRequests))) {
        qca_err("WMI_SERVICE_READY memory request set is incomplete");
        return -1;
    }
    fPci->setDiagProp("QCAWmiSvcReady", 1);
    fPci->setDiagProp("QCAWmiChunks", fMemChunkCount);
    fPci->setDiagProp("QCAWmiRxFullReord", fRxFullReorder ? 1U : 0U);
    qca_info("WMI_SERVICE_READY accepted; allocated %u DMA chunks (rx_full_reorder=%u)",
             fMemChunkCount, fRxFullReorder ? 1U : 0U);
    return 0;
}

int QCAWMI::waitReady(u8 mac[6])
{
    HeapBuffer eventBuf(1024);
    if (!eventBuf.data) return -1;
    const u8 *event = eventBuf.data;
    u32 eventLength = eventBuf.size;
    if (!mac || receiveEvent(WMI_EVENT_READY, eventBuf.data, &eventLength) != 0) return -1;
    u32 offset = 0;
    while (offset + sizeof(WmiTlvHeader) <= eventLength) {
        WmiTlvHeader h;
        memcpy(&h, event + offset, sizeof(h));
        offset += sizeof(h);
        u16 tag = le16_to_cpu(h.tag), len = le16_to_cpu(h.len);
        if (len > eventLength - offset) return -1;
        if (tag == TAG_STRUCT_READY) {
            if (len < sizeof(WmiReadyEvent)) return -1;
            WmiReadyEvent ready;
            memcpy(&ready, event + offset, sizeof(ready));
            if (le32_to_cpu(ready.status) != 0) return -1;
            memcpy(mac, ready.mac, 6);
            fPci->setDiagProp("QCAWmiReady", 1);
            return 0;
        }
        offset += len;
    }
    return -1;
}

int QCAWMI::sendInitCmd()
{
    HeapBuffer payloadBuf(1536);
    if (!payloadBuf.data) return -1;
    u8 *payload = payloadBuf.data;
    memset(payload, 0, payloadBuf.size);
    u32 offset = 0;
    WmiInitCommand init = {};
    init.abi.ver0 = cpu_to_le32(WMI_TLV_ABI_VER0);
    init.abi.ver1 = cpu_to_le32(WMI_TLV_ABI_VER1);
    init.abi.ns0 = cpu_to_le32(WMI_TLV_ABI_NS0);
    init.abi.ns1 = cpu_to_le32(WMI_TLV_ABI_NS1);
    init.abi.ns2 = cpu_to_le32(WMI_TLV_ABI_NS2);
    init.abi.ns3 = cpu_to_le32(WMI_TLV_ABI_NS3);
    init.numChunks = cpu_to_le32(fMemChunkCount);
    appendTlv(payload, &offset, TAG_STRUCT_INIT, &init, sizeof(init));

    WmiResourceConfig cfg = {};
    cfg.numVdevs = cpu_to_le32(4);
    cfg.numPeers = cpu_to_le32(33);
    cfg.numOffloadPeers = cpu_to_le32(fRxFullReorder ? 4U : 0U);
    cfg.numOffloadReorder = cpu_to_le32(fRxFullReorder ? 4U : 0U);
    cfg.numPeerKeys = cpu_to_le32(2);
    cfg.numTids = cpu_to_le32(66);
    cfg.astSkid = cpu_to_le32(0x10);
    // The radio test uses the same mask during INIT and PDEV setup.
    cfg.txChainMask = cpu_to_le32(WMI_TLV_INIT_CHAIN_MASK);
    cfg.rxChainMask = cpu_to_le32(WMI_TLV_INIT_CHAIN_MASK);
    cfg.rxDecap = cpu_to_le32(WMI_RX_DECAP_NATIVE_WIFI);
    for (unsigned i = 0; i < 3; ++i) cfg.rxTimeout[i] = cpu_to_le32(0x64);
    cfg.rxTimeout[3] = cpu_to_le32(0x28);
    cfg.scanPending = cpu_to_le32(4);
    cfg.bmissVdevs = cpu_to_le32(4);
    cfg.roamVdevs = cpu_to_le32(4);
    cfg.roamProfiles = cpu_to_le32(8);
    cfg.txLogSize = cpu_to_le32(0x400);
    cfg.wdsEntries = cpu_to_le32(0x20);
    cfg.gtkVdevs = cpu_to_le32(2);
    cfg.msduDesc = cpu_to_le32(1024 + 32);
    cfg.maxFragEntries = cpu_to_le32(2);
    cfg.tdlsVdevs = cpu_to_le32(1);
    cfg.tdlsEntries = cpu_to_le32(0x20);
    cfg.beaconVdevs = cpu_to_le32(2);
    cfg.multicastFilters = cpu_to_le32(5);
    cfg.wowFilters = cpu_to_le32(22);
    cfg.keepAlivePatterns = cpu_to_le32(6);
    cfg.tdlsSleepSta = cpu_to_le32(1);
    cfg.tdlsBufferSta = cpu_to_le32(1);
    appendTlv(payload, &offset, TAG_STRUCT_RESOURCE_CONFIG, &cfg, sizeof(cfg));

    u32 chunkBytes = fMemChunkCount * (sizeof(WmiTlvHeader) + sizeof(WmiHostMemChunk));
    WmiTlvHeader arrayHeader;
    arrayHeader.len = cpu_to_le16((u16)chunkBytes);
    arrayHeader.tag = cpu_to_le16(TAG_ARRAY_STRUCT);
    memcpy(payload + offset, &arrayHeader, sizeof(arrayHeader));
    offset += sizeof(arrayHeader);
    for (u32 i = 0; i < fMemChunkCount; ++i) {
        WmiHostMemChunk chunk = {};
        u64 paddr = fMemChunks[i]->getPhysicalAddress();
        chunk.reqId = cpu_to_le32(fMemReqIds[i]);
        chunk.addressLow = cpu_to_le32((u32)paddr);
        chunk.size = cpu_to_le32((u32)fMemChunks[i]->getLength());
        chunk.addressHigh = cpu_to_le32((u32)(paddr >> 32));
        appendTlv(payload, &offset, TAG_STRUCT_HOST_MEM_CHUNK, &chunk, sizeof(chunk));
    }
    qca_info("Sending WMI-TLV INIT with %u firmware memory chunks", fMemChunkCount);
    fPci->setDiagProp("QCAWmiRxChainMask", WMI_TLV_INIT_CHAIN_MASK);
    return sendWmiCmd(WMI_INIT_CMDID, payload, offset);
}

int QCAWMI::createVdev(u32 vdevId, const u8 *mac)
{
    if (!mac) return -1;
    qca_info("WMI: creating station VDEV %u", vdevId);
    WmiVdevCreate cmd = {};
    cmd.id = cpu_to_le32(vdevId);
    cmd.type = cpu_to_le32(2); /* WMI_VDEV_TYPE_STA */
    memcpy(cmd.mac.address, mac, 6);
    u8 tlv[sizeof(WmiTlvHeader) + sizeof(cmd)];
    u32 offset = 0;
    appendTlv(tlv, &offset, TAG_STRUCT_VDEV_CREATE, &cmd, sizeof(cmd));
    return sendWmiCmd(WMI_VDEV_CREATE_CMDID, tlv, offset);
}

bool QCAWMI::resetRxFilter(const u8 mac[6])
{
    // ath10k uses a temporary STA VDEV to initialize the QCA9377 MAC filters.
    const u32 vdevId = 0;
    if (createVdev(vdevId, mac) != 0) {
        fPci->setDiagStr("QCARxFilterReset", "create-send-failed");
        return false;
    }

    if (deleteVdev(vdevId) != 0) {
        fPci->setDiagStr("QCARxFilterReset", "delete-send-failed");
        return false;
    }

    // Synchronize WMI before programming the HTT RX ring on its separate pipe.
    return confirmWmiEcho(0x0ba991e9, "QCARxFilterReset");
}

int QCAWMI::deleteVdev(u32 vdevId)
{
    const __le32 id = cpu_to_le32(vdevId);
    u8 command[sizeof(WmiTlvHeader) + sizeof(id)];
    u32 offset = 0;
    appendTlv(command, &offset, TAG_STRUCT_VDEV_DELETE, &id, sizeof(id));
    return sendWmiCmd(WMI_VDEV_DELETE_CMDID, command, offset);
}

int QCAWMI::sendWmiEcho(u32 barrierValue)
{
    const __le32 value = cpu_to_le32(barrierValue);
    u8 command[sizeof(WmiTlvHeader) + sizeof(value)];
    u32 offset = 0;
    appendTlv(command, &offset, TAG_STRUCT_ECHO_CMD, &value, sizeof(value));
    return sendWmiCmd(WMI_ECHO_ID, command, offset);
}

bool QCAWMI::confirmWmiEcho(u32 barrierValue, const char *statusProperty)
{
    if (sendWmiEcho(barrierValue) != 0) {
        fPci->setDiagStr(statusProperty, "echo-send-failed");
        return false;
    }
    u8 response[128];
    u32 responseLength = sizeof(response);
    if (receiveEvent(WMI_ECHO_ID, response, &responseLength) != 0) {
        fPci->setDiagStr(statusProperty, "echo-timeout");
        return false;
    }
    for (u32 offset = 0; offset + sizeof(WmiTlvHeader) <= responseLength;) {
        WmiTlvHeader tlv;
        memcpy(&tlv, response + offset, sizeof(tlv));
        offset += sizeof(tlv);
        const u16 length = le16_to_cpu(tlv.len);
        if (length > responseLength - offset) break;
        if (le16_to_cpu(tlv.tag) == TAG_STRUCT_ECHO_EVENT && length >= sizeof(__le32) &&
            readLE32(response + offset) == barrierValue) {
            fPci->setDiagStr(statusProperty, "echo-confirmed");
            return true;
        }
        offset += length;
    }
    fPci->setDiagStr(statusProperty, "invalid-echo");
    return false;
}

#if QCA_ATH10K_RADIO_TEST || QCA_NATIVE_JOIN_TEST
int QCAWMI::sendTripleParamCmd(u32 cmdId, u16 tag, u32 first, u32 second, u32 third)
{
    const __le32 fields[] = {cpu_to_le32(first), cpu_to_le32(second), cpu_to_le32(third)};
    u8 command[sizeof(WmiTlvHeader) + sizeof(fields)];
    u32 offset = 0;
    appendTlv(command, &offset, tag, fields, sizeof(fields));
    return sendWmiCmd(cmdId, command, offset);
}
#endif

#if QCA_ATH10K_RADIO_TEST
int QCAWMI::setPdevParam(u32 parameter, u32 value)
{
    // WMI-TLV reserves the first word for the PDEV ID.
    return sendTripleParamCmd(WMI_PDEV_SET_PARAM_CMDID, TAG_STRUCT_PDEV_SET_PARAM, 0, parameter, value);
}

bool QCAWMI::configureRadioChains()
{
    const u32 parameters[] = {WMI_PDEV_PARAM_TX_CHAIN_MASK, WMI_PDEV_PARAM_RX_CHAIN_MASK};
    for (u32 parameter : parameters) {
        if (setPdevParam(parameter, WMI_TLV_INIT_CHAIN_MASK) != 0) {
            fPci->setDiagStr("QCARadioChainSetup", parameter == WMI_PDEV_PARAM_TX_CHAIN_MASK
                ? "tx-mask-send-failed" : "rx-mask-send-failed");
            return false;
        }
    }
    fPci->setDiagProp("QCARadioChainMask", WMI_TLV_INIT_CHAIN_MASK);
    if (!confirmWmiEcho(0x0ba991eb, "QCARadioChainSetup")) {
        return false;
    }
#if QCA_NATIVE_JOIN_TEST
    const struct {
        u32 parameter;
        u32 value;
    } pdevDefaults[] = {
        {WMI_PDEV_PARAM_PMF_QOS, 1},
        {WMI_PDEV_PARAM_DYNAMIC_BW, 1},
        {WMI_PDEV_PARAM_IDLE_PS_CONFIG, 1},
        {WMI_PDEV_PARAM_ARP_AC_OVERRIDE, 0},
        {WMI_PDEV_PARAM_ANI_ENABLE, 1},
    };
    for (const auto &entry : pdevDefaults) {
        if (setPdevParam(entry.parameter, entry.value) != 0) {
            fPci->setDiagStr("QCAPdevDefaultSetup", "param-send-failed");
            return false;
        }
    }
    if (fBurstSupported && setPdevParam(WMI_PDEV_PARAM_BURST_ENABLE, 0) != 0) {
        fPci->setDiagStr("QCAPdevDefaultSetup", "burst-send-failed");
        return false;
    }
    return confirmWmiEcho(0x0ba991ec, "QCAPdevDefaultSetup");
#else
    return true;
#endif
}
#endif

#if QCA_NATIVE_JOIN_TEST
int QCAWMI::setVdevParam(u32 vdevId, u32 parameter, u32 value)
{
    return sendTripleParamCmd(WMI_VDEV_SET_PARAM_CMDID, TAG_STRUCT_VDEV_SET_PARAM,
                              vdevId, parameter, value);
}

int QCAWMI::setStaPsParam(u32 vdevId, u32 parameter, u32 value)
{
    return sendTripleParamCmd(WMI_STA_POWERSAVE_PARAM_CMDID, TAG_STRUCT_STA_PS_PARAM,
                              vdevId, parameter, value);
}

int QCAWMI::setStaPsMode(u32 vdevId, u32 mode)
{
    const __le32 fields[] = {cpu_to_le32(vdevId), cpu_to_le32(mode)};
    u8 command[sizeof(WmiTlvHeader) + sizeof(fields)];
    u32 offset = 0;
    appendTlv(command, &offset, TAG_STRUCT_STA_PS_MODE, fields, sizeof(fields));
    return sendWmiCmd(WMI_STA_POWERSAVE_MODE_CMDID, command, offset);
}

bool QCAWMI::configureStationVdev(u32 vdevId, bool enablePs)
{
    const char *diagKey = (vdevId == 0 && fJoin.stage == JoinStage::Idle) ? "QCAVdev0PsSetup" : "QCAJoinPsSetup";
    if (setVdevParam(vdevId, WMI_VDEV_PARAM_NSS, 1) != 0) {
        fPci->setDiagStr(diagKey, "nss-send-failed");
        return false;
    }
    const struct {
        u32 parameter;
        u32 value;
    } psParams[] = {
        {WMI_STA_PS_PARAM_RX_WAKE_POLICY, 0},
        {WMI_STA_PS_PARAM_TX_WAKE_THRESHOLD, 1},
        {WMI_STA_PS_PARAM_PSPOLL_COUNT, 0},
        {WMI_STA_PS_PARAM_INACTIVITY_TIME, 100},
        {WMI_STA_PS_PARAM_UAPSD, 0},
    };
    for (const auto &entry : psParams) {
        if (setStaPsParam(vdevId, entry.parameter, entry.value) != 0) {
            fPci->setDiagStr(diagKey, "ps-param-send-failed");
            return false;
        }
    }
    if (setStaPsMode(vdevId, enablePs ? WMI_STA_PS_MODE_ENABLED : WMI_STA_PS_MODE_DISABLED) != 0) {
        fPci->setDiagStr(diagKey, "ps-mode-send-failed");
        return false;
    }
    fPci->setDiagStr(diagKey, enablePs ? "enabled" : "disabled");
    return true;
}
#endif

void QCAWMI::configureActiveScan()
{
#if QCA_ACTIVE_SCAN_TEST
    QCARegulatory::Domain domain = {};
    if (!QCARegulatory::resolve(fEepromRegDomain, domain)) {
        fPci->setDiagStr("QCARegDomainSetup", "unmapped-eeprom-code");
        return;
    }
#if !QCA_ATH10K_PASSIVE_TEST
    if (programTestScanChannels() != 0) {
        fPci->setDiagStr("QCARegDomainSetup", "channel-list-send-failed");
        return;
    }
#endif

    // ath10k uses the same regulatory pair for both bands on this WMI ABI.
    const __le32 code = cpu_to_le32(domain.code);
    // WMI-TLV starts with a reserved PDEV ID before the five regulatory fields.
    const __le32 fields[] = {0, code, code, code, cpu_to_le32(domain.ctl2GHz), cpu_to_le32(domain.ctl5GHz)};
    u8 command[sizeof(WmiTlvHeader) + sizeof(fields)];
    u32 offset = 0;
    appendTlv(command, &offset, TAG_STRUCT_PDEV_SET_REGDOMAIN, fields, sizeof(fields));
    fPci->setDiagProp("QCARegDomainPair", domain.code);
    const int result = sendWmiCmd(WMI_PDEV_SET_REGDOMAIN_CMDID, command, offset);
    if (result != 0) {
        fPci->setDiagStr("QCARegDomainSetup", "regdomain-send-failed");
        return;
    }
#if QCA_ATH10K_PASSIVE_TEST
    // Match Ath10kMac's setup order: regulatory domain, power limits, channel list.
    if (setPdevParam(WMI_PDEV_PARAM_TXPOWER_LIMIT_2G, fTxPowerHalfDbm) != 0 ||
        setPdevParam(WMI_PDEV_PARAM_TXPOWER_LIMIT_5G, fTxPowerHalfDbm) != 0) {
        fPci->setDiagStr("QCARegDomainSetup", "power-limit-send-failed");
        return;
    }
    fPci->setDiagProp("QCAScanPowerHalfDbm", fTxPowerHalfDbm);
    if (programTestScanChannels() != 0) {
        fPci->setDiagStr("QCARegDomainSetup", "channel-list-send-failed");
        return;
    }
#endif
    fActiveScanConfigured = confirmWmiEcho(0x0ba991ea, "QCARegDomainSetup");
#endif
}

int QCAWMI::sendVdevStart(u32 vdevId, u32 channel, u32 chWidth,
                         const u8 *ssid, u32 ssidLength, u32 explicitPhyMode,
                         u32 centerFreq1, bool allowHt, bool allowVht)
{
    qca_info("WMI: starting VDEV %u on channel %u (width %u MHz)", vdevId, channel, chWidth);
    if (!channel || channel > 196 || ssidLength > 32 ||
        (ssidLength && !ssid)) return -1;
    WmiVdevStart cmd = {};
    cmd.vdevId = cpu_to_le32(vdevId);
    cmd.beaconInterval = cpu_to_le32(100);
    cmd.dtimPeriod = cpu_to_le32(1);
    cmd.ssid.length = cpu_to_le32(ssidLength);
    if (ssidLength) memcpy(cmd.ssid.bytes, ssid, ssidLength);
    WmiChannel chan = {};
    u32 frequency = QCAScanChannels::channelToFrequency(channel);
    if (!frequency) {
        frequency = channel <= 13 ? 2407 + channel * 5 : (channel == 14 ? 2484 : 5000 + channel * 5);
    }
    const bool fiveGHz = channel > 14;
    u32 mode = explicitPhyMode;
    if (mode == UINT32_MAX) {
        if (fiveGHz) {
            if (allowVht) {
                mode = chWidth >= 80 ? QCAJoinDiag::kWmiPhyMode11AcVht80
                                     : (chWidth >= 40 ? QCAJoinDiag::kWmiPhyMode11AcVht40 : QCAJoinDiag::kWmiPhyMode11AcVht20);
            } else if (allowHt) {
                mode = chWidth >= 40 ? QCAJoinDiag::kWmiPhyMode11NaHt40 : QCAJoinDiag::kWmiPhyMode11NaHt20;
            } else {
                mode = QCAJoinDiag::kWmiPhyMode11A;
            }
        } else {
            mode = allowHt
                ? (chWidth >= 40 ? QCAJoinDiag::kWmiPhyMode11NgHt40 : QCAJoinDiag::kWmiPhyMode11NgHt20)
                : QCAJoinDiag::kWmiPhyMode11G;
        }
    }
    chan.frequency = cpu_to_le32(frequency);
    chan.center1 = cpu_to_le32(centerFreq1 ? centerFreq1 : frequency);
    const u32 dfsFlag = QCAScanChannels::isDfsChannel5G(channel) ? QCAJoinDiag::kWmiChanFlagDfs : 0U;
    chan.flags = cpu_to_le32(mode | dfsFlag |
        (allowHt ? QCAJoinDiag::kWmiChanFlagAllowHt : 0U) |
        (allowVht ? QCAJoinDiag::kWmiChanFlagAllowVht : 0U));
    chan.regInfo0 = cpu_to_le32(QCAJoinDiag::encodeChannelRegInfo0(fTxPowerHalfDbm));
    chan.regInfo1 = cpu_to_le32(QCAJoinDiag::encodeChannelRegInfo1(fTxPowerHalfDbm));
    u8 tlv[sizeof(WmiTlvHeader) * 3 + sizeof(cmd) + sizeof(chan)];
    u32 offset = 0;
    appendTlv(tlv, &offset, TAG_STRUCT_VDEV_START, &cmd, sizeof(cmd));
    appendTlv(tlv, &offset, TAG_STRUCT_CHANNEL, &chan, sizeof(chan));
    appendTlv(tlv, &offset, TAG_ARRAY_STRUCT, nullptr, 0);
    return sendWmiCmd(WMI_VDEV_START_REQUEST_CMDID, tlv, offset);
}

int QCAWMI::startVdev(u32 vdevId, u32 channel, u32 chWidth, const u8 *ssid, u32 ssidLength)
{
    if (sendVdevStart(vdevId, channel, chWidth, ssid, ssidLength) != 0) return -1;

    /* VDEV start is asynchronous in WMI-TLV. Do not create/associate the peer
     * until firmware confirms that it accepted this channel configuration. */
    u8 response[512];
    u32 responseLength = sizeof(response);
    if (receiveEvent(WMI_EVENT_VDEV_START_RESPONSE, response, &responseLength) != 0) {
        qca_err("Timed out waiting for WMI VDEV start response");
        return -1;
    }
    bool foundResponse = false;
    u32 responseStatus = 0xFFFFFFFFU;
    for (u32 cursor = 0; cursor + sizeof(WmiTlvHeader) <= responseLength;) {
        WmiTlvHeader header;
        memcpy(&header, response + cursor, sizeof(header));
        cursor += sizeof(header);
        const u16 tag = le16_to_cpu(header.tag);
        const u16 length = le16_to_cpu(header.len);
        if (length > responseLength - cursor) break;
        if (tag == TAG_STRUCT_VDEV_START_RESPONSE && length >= 16) {
            const u32 responseVdev = readLE32(response + cursor);
            responseStatus = readLE32(response + cursor + 12);
            foundResponse = responseVdev == vdevId;
            break;
        }
        cursor += length;
    }
    if (!foundResponse || responseStatus != 0) {
        qca_err("Firmware rejected VDEV %u start (status %u)", vdevId, responseStatus);
        return -1;
    }
    return 0;
}

int QCAWMI::stopVdev(u32 vdevId)
{
    qca_info("WMI: stopping VDEV %u", vdevId);
    WmiVdevStop cmd = { cpu_to_le32(vdevId) };
    u8 tlv[sizeof(WmiTlvHeader) + sizeof(cmd)];
    u32 offset = 0;
    appendTlv(tlv, &offset, TAG_STRUCT_VDEV_STOP, &cmd, sizeof(cmd));
    return sendWmiCmd(WMI_VDEV_STOP_CMDID, tlv, offset);
}

#if QCA_PASSIVE_SCAN_TEST || QCA_ACTIVE_SCAN_TEST
int QCAWMI::programTestScanChannels()
{
    const auto &channels = QCAScanChannels::kTestChannels;
    const u32 nChannels = sizeof(channels) / sizeof(channels[0]);
    __le32 nChannelsLE = cpu_to_le32(nChannels);
    u8 list[sizeof(WmiTlvHeader) * 2 + sizeof(nChannelsLE) +
            nChannels * (sizeof(WmiTlvHeader) + sizeof(WmiChannel))] = {};
    u32 listOffset = 0;
    appendTlv(list, &listOffset, TAG_STRUCT_SCAN_CHAN_LIST, &nChannelsLE, sizeof(nChannelsLE));
    const WmiTlvHeader channelArray = {
        cpu_to_le16(nChannels * (sizeof(WmiTlvHeader) + sizeof(WmiChannel))),
        cpu_to_le16(TAG_ARRAY_STRUCT)
    };
    memcpy(list + listOffset, &channelArray, sizeof(channelArray));
    listOffset += sizeof(channelArray);
    for (u32 channel : channels) {
        WmiChannel entry = {};
        const u32 freq = QCAScanChannels::channelToFrequency(channel);
        const bool fiveGHz = QCAScanChannels::is5GHzChannel(channel);
        const bool dfs = QCAScanChannels::isDfsChannel5G(channel);
        entry.frequency = cpu_to_le32(freq ? freq : (2407 + channel * 5));
        entry.center1 = entry.frequency;
        u32 flags = fiveGHz ? WMI_MODE_11A : WMI_MODE_11G;
        if (QCA_PASSIVE_SCAN_TEST || QCA_ATH10K_PASSIVE_TEST || dfs) {
            flags |= WMI_CHAN_FLAG_PASSIVE;
        }
        if (dfs) flags |= QCAJoinDiag::kWmiChanFlagDfs;
        if (fHwHtCaps & QCAJoinDiag::kWmiHtCapEnabled) flags |= QCAJoinDiag::kWmiChanFlagAllowHt;
        if (fiveGHz && fHwVhtCaps) flags |= QCAJoinDiag::kWmiChanFlagAllowVht;
        entry.flags = cpu_to_le32(flags);
#if QCA_ACTIVE_SCAN_TEST
        entry.regInfo0 = cpu_to_le32(QCAJoinDiag::encodeChannelRegInfo0(fTxPowerHalfDbm));
        entry.regInfo1 = cpu_to_le32(QCAJoinDiag::encodeChannelRegInfo1(fTxPowerHalfDbm));
#endif
        appendTlv(list, &listOffset, TAG_STRUCT_CHANNEL, &entry, sizeof(entry));
    }
    const int listRet = sendWmiCmd(WMI_SCAN_CHAN_LIST_CMDID, list, listOffset);
    fPci->setDiagProp("QCAScanChanListRet", (u32)listRet);
    if (listRet == 0) fPci->setDiagProp("QCAScanProgrammedChannels", nChannels);
    return listRet;
}
#endif

IOReturn QCAWMI::startScan(const u8 *requestedChannels)
{
#if QCA_PASSIVE_SCAN_TEST || QCA_ACTIVE_SCAN_TEST
    const auto &channels = QCAScanChannels::kTestChannels;
    constexpr u32 channelCapacity = sizeof(channels) / sizeof(channels[0]);
#if QCA_ATH10K_TAHOE_TEST
    fPci->setDiagStr("QCAScanProfile", "ath10k-tahoe-passive-2g-5g");
#elif QCA_ATH10K_PASSIVE_TEST
    fPci->setDiagStr("QCAScanProfile", "ath10k-passive-2g-5g");
#elif QCA_ATH10K_RADIO_TEST
    fPci->setDiagStr("QCAScanProfile", "ath10k-radio-active-2g-5g");
#else
    fPci->setDiagStr("QCAScanProfile", QCA_PASSIVE_SCAN_TEST ? "passive-2g-5g" : "active-regdomain-2g-5g");
#endif
#if QCA_ACTIVE_SCAN_TEST
    if (!fActiveScanConfigured) return kIOReturnNotReady;
#else
    const int listRet = programTestScanChannels();
    if (listRet != 0) return kIOReturnIOError;
#endif
#else
    static const u8 channels[] = {
        1,2,3,4,5,6,7,8,9,10,11,12,13,14,
        36,40,44,48,52,56,60,64,100,104,108,112,116,120,124,128,
        132,136,140,144,149,153,157,161,165
    };
    constexpr u32 channelCapacity = sizeof(channels) / sizeof(channels[0]);
#endif
    __le32 channelFrequencies[channelCapacity];
    u32 nChannels = 0;
    for (uint8_t c : channels) {
        if (!QCAScanChannels::includes(requestedChannels, c)) continue;
        const u32 freq = QCAScanChannels::channelToFrequency(c);
        channelFrequencies[nChannels++] = cpu_to_le32(freq ? freq : (c <= 13 ? 2407 + c * 5 : 5000 + c * 5));
    }
    fPci->setDiagProp("QCAScanMatchedChannels", nChannels);
    if (!nChannels) {
        fPci->setDiagProp("QCAScanNoChannelOverlap", ++fScanNoChannelOverlap);
        return kIOReturnUnsupported;
    }
    WmiStartScan cmd = {};
    cmd.common.requestorId = cpu_to_le32(kScanRequestor);
    cmd.common.vdevId = 0;
    cmd.common.priority = cpu_to_le32(1);
    cmd.common.notifyEvents = cpu_to_le32(0x11F);
    cmd.common.activeDwell = cpu_to_le32(50);
    cmd.common.passiveDwell = cpu_to_le32(150);
    cmd.common.minRest = cpu_to_le32(50);
    cmd.common.maxRest = cpu_to_le32(500);
    cmd.common.maxScanTime = cpu_to_le32(20000);
    cmd.common.probeDelay = cpu_to_le32(5);
    // WMI-TLV inverts the probe-request filter flag compared with other WMI ABIs.
    const u32 scanFlags = WMI_SCAN_CHAN_STAT_EVENT | WMI_SCAN_FILTER_PROBE_REQ;
    cmd.numChannels = cpu_to_le32(nChannels);
    cmd.numBssids = cpu_to_le32(1);
    WmiMacAddress bssid = {};
    memset(bssid.address, 0xff, sizeof(bssid.address));
    // A single zero-length SSID requests broadcast probes on ath10k.
    const WmiSSID wildcardSsid = {};
    constexpr u16 scanSsidsLength = (QCA_ACTIVE_SCAN_TEST && !QCA_ATH10K_PASSIVE_TEST)
        ? sizeof(wildcardSsid) : 0;
#if QCA_ATH10K_PASSIVE_TEST
    // Match the disconnected passive scan that reported beacons on this card.
    cmd.common.notifyEvents = cpu_to_le32(0x1FF);
#if QCA_ATH10K_TAHOE_TEST
    // Keep the full 11-channel disconnected scan within Tahoe's retry window.
    // 120 ms still spans one typical 100-TU beacon interval.
    cmd.common.passiveDwell = cpu_to_le32(120);
    cmd.common.minRest = cpu_to_le32(20);
    cmd.common.maxRest = cpu_to_le32(80);
    cmd.common.maxScanTime = cpu_to_le32(2500);
#else
    const u32 passiveMaxMs = nChannels * 250U;
    cmd.common.passiveDwell = cpu_to_le32(140);
    cmd.common.minRest = cpu_to_le32(25);
    cmd.common.maxRest = cpu_to_le32(100);
    cmd.common.maxScanTime = cpu_to_le32(passiveMaxMs < 3000U ? 3000U : (passiveMaxMs > 12000U ? 12000U : passiveMaxMs));
#endif
    cmd.common.scanFlags = cpu_to_le32(scanFlags | WMI_SCAN_FLAG_PASSIVE);
#elif QCA_ACTIVE_SCAN_TEST
    cmd.common.notifyEvents = cpu_to_le32(0x11f | WMI_SCAN_EVENT_START_FAILED);
    cmd.common.scanFlags = cpu_to_le32(scanFlags);
    cmd.numSsids = cpu_to_le32(1);
    cmd.numProbes = cpu_to_le32(3);
#elif QCA_PASSIVE_SCAN_TEST
    cmd.common.notifyEvents = cpu_to_le32(0x11f | WMI_SCAN_EVENT_START_FAILED);
    cmd.common.passiveDwell = cpu_to_le32(250);
    cmd.common.scanFlags = cpu_to_le32(scanFlags | WMI_SCAN_FLAG_PASSIVE);
#else
    cmd.common.scanFlags = cpu_to_le32(scanFlags);
    cmd.numProbes = cpu_to_le32(3);
    cmd.mac = bssid;
    memset(cmd.mask.address, 0xff, sizeof(cmd.mask.address));
#endif

    u8 payload[sizeof(WmiTlvHeader) * 5 + sizeof(cmd) + sizeof(channelFrequencies) +
               sizeof(WmiMacAddress) + scanSsidsLength] = {};
    if (!fEventLock) return kIOReturnNotReady;
    IOLockLock(fEventLock);
#if QCA_NATIVE_JOIN_TEST
    if (fJoin.stage != JoinStage::Idle && fJoin.stage != JoinStage::Connected) {
        const bool needsReset = fJoin.stage == JoinStage::ResetRequired;
        IOLockUnlock(fEventLock);
        return needsReset ? kIOReturnNotReady : kIOReturnBusy;
    }
    if (fJoin.stage == JoinStage::Connected) {
        const u32 connectedMaxMs = (nChannels <= 12U) ? 3500U : (nChannels * 260U > 10000U ? 10000U : nChannels * 260U);
        cmd.common.vdevId = cpu_to_le32(fJoin.vdevId);
        cmd.common.passiveDwell = cpu_to_le32(110);
        cmd.common.minRest = cpu_to_le32(50);
        cmd.common.maxRest = cpu_to_le32(120);
        cmd.common.maxScanTime = cpu_to_le32(connectedMaxMs);
    }
#endif
    if (fScanId) {
        IOLockUnlock(fEventLock);
        return kIOReturnBusy;
    }
    fNextScanId = 0xa000 | ((fNextScanId + 1) & 0xfff);
    cmd.common.scanId = cpu_to_le32(fNextScanId);
    u32 offset = 0;
    appendTlv(payload, &offset, TAG_STRUCT_START_SCAN, &cmd, sizeof(cmd));
    appendTlv(payload, &offset, TAG_ARRAY_UINT32, channelFrequencies, static_cast<u16>(nChannels * sizeof(__le32)));
    appendTlv(payload, &offset, TAG_ARRAY_FIXED_STRUCT, &wildcardSsid, scanSsidsLength);
    appendTlv(payload, &offset, TAG_ARRAY_FIXED_STRUCT, &bssid, sizeof(bssid));
    appendTlv(payload, &offset, TAG_ARRAY_BYTE, nullptr, 0); /* probe request IEs */
    qca_info("WMI-TLV: starting scan over %u channels", nChannels);
    clock_get_uptime(&fScanStarted);
    const int ret = sendWmiCmd(WMI_START_SCAN_CMDID, payload, offset);
    if (ret == 0) {
        fScanId = fNextScanId;
        fScanVdevId = le32_to_cpu(cmd.common.vdevId);
        fScanChannelCount = nChannels;
        fPci->setDiagProp("QCAScanChannelCount", fScanChannelCount);
        clock_interval_to_deadline(le32_to_cpu(cmd.common.maxScanTime) + 3000, 1000000, &fScanDeadline);
    }
#if QCA_NATIVE_JOIN_TEST
    if (ret != 0) fScanStateUnconfirmed = true;
#endif
    IOLockUnlock(fEventLock);
    fPci->setDiagProp("QCAScanDwellMs", le32_to_cpu(cmd.common.passiveDwell));
    fPci->setDiagProp("QCAScanCmdRet", (u32)ret);
    return ret == 0 ? kIOReturnSuccess : kIOReturnIOError;
}

IOReturn QCAWMI::abortScan()
{
    if (!fEventLock) return kIOReturnNotReady;
    IOLockLock(fEventLock);
    int ret = 0;
    if (fScanId && !fScanAbortRequested) {
        // WMI_STOP_SCAN fixed TLV: requestor, scan ID, stop one scan, scan VDEV.
        const __le32 fields[] = {
            cpu_to_le32(kScanRequestor), cpu_to_le32(fScanId), 0, cpu_to_le32(fScanVdevId)
        };
        u8 payload[sizeof(WmiTlvHeader) + sizeof(fields)];
        u32 offset = 0;
        appendTlv(payload, &offset, TAG_STRUCT_STOP_SCAN, fields, sizeof(fields));
        ret = sendWmiCmd(WMI_STOP_SCAN_CMDID, payload, offset);
        if (ret == 0) {
            fScanAbortRequested = true;
            clock_interval_to_deadline(3000, 1000000, &fScanDeadline);
        }
        fPci->setDiagProp("QCAScanAbortRet", static_cast<u32>(ret));
    }
    IOLockUnlock(fEventLock);
    return ret == 0 ? kIOReturnSuccess : kIOReturnIOError;
}

#if QCA_NATIVE_JOIN_TEST
void QCAWMI::rememberScanSecurity(const u8 *frame, u32 length, u32 channel)
{
    // Called under fEventLock with beacons/probe responses validated by WMI.
    constexpr u32 kFixedLength = 36;
    if (length < kFixedLength) return;
    if (const u8 converted = QCAScanChannels::frequencyToChannel(channel)) {
        channel = converted;
    }
    const u8 *ies = frame + kFixedLength;
    const u32 iesLength = length - kFixedLength;
    const u32 elemChannel = QCARsn::extractBeaconChannel(ies, iesLength, channel);
    const u32 storeChannel = elemChannel ? elemChannel : channel;
    if (!QCAScanChannels::isValidChannel(storeChannel)) return;

    const u8 *ta = frame + 10;
    const u8 *bssid = frame + 16;
    if (!QCAStationManagement::unicastAddress(bssid) ||
        !QCAStationManagement::unicastAddress(ta)) {
        return;
    }

    QCARsn::Profile parsedRsn = {};
    const auto parsedStatus = QCARsn::selectWpa2PersonalFromElements(ies, iesLength, parsedRsn);
    QCAStationManagement::HtWmmApCaps parsedApCaps = {};
    (void)QCAStationManagement::extractHtWmmCaps(ies, iesLength, parsedApCaps);

    ScanSecurity *entry = &fScanSecurity[0];
    for (auto &candidate : fScanSecurity) {
        if (candidate.channel == storeChannel && memcmp(candidate.bssid, bssid, 6) == 0) {
            entry = &candidate;
            break;
        }
        if (candidate.validUntil < entry->validUntil) entry = &candidate;
    }

    uint64_t now = 0;
    clock_get_uptime(&now);
    const bool sameSlotValid = entry->channel == storeChannel &&
        memcmp(entry->bssid, bssid, sizeof(entry->bssid)) == 0 &&
        entry->validUntil > now;
    auto capRichness = [](const QCAStationManagement::HtWmmApCaps &caps) {
        return caps.hasVht ? 3 : (caps.hasHt ? 2 : (caps.hasWmm ? 1 : 0));
    };
    if (sameSlotValid &&
        entry->status == QCARsn::Status::Selected &&
        parsedStatus == QCARsn::Status::Missing) {
        if (capRichness(parsedApCaps) >= capRichness(entry->apCaps)) {
            entry->apCaps = parsedApCaps;
        }
        return;
    }

    memcpy(entry->bssid, bssid, sizeof(entry->bssid));
    entry->channel = static_cast<u8>(storeChannel);
    clock_interval_to_deadline(120000, 1000000, &entry->validUntil);
    entry->status = parsedStatus;
    entry->rsn = parsedRsn;
    if (!sameSlotValid || capRichness(parsedApCaps) >= capRichness(entry->apCaps)) {
        entry->apCaps = parsedApCaps;
    }
}

QCARsn::Status QCAWMI::selectJoinRsn(const u8 *bssid, u32 channel, QCARsn::Profile &profile,
                                     const char *&source) const
{
    uint64_t now;
    clock_get_uptime(&now);
    const ScanSecurity *bssidMatch = nullptr;
    for (const auto &entry : fScanSecurity) {
        if (entry.validUntil <= now || memcmp(entry.bssid, bssid, sizeof(entry.bssid)) != 0) {
            continue;
        }
        if (entry.channel == channel) {
            if (entry.status == QCARsn::Status::Selected) profile = entry.rsn;
            source = "scan-exact";
            return entry.status;
        }
        if (!bssidMatch ||
            (entry.status == QCARsn::Status::Selected && bssidMatch->status != QCARsn::Status::Selected) ||
            (entry.status == bssidMatch->status && entry.validUntil >= bssidMatch->validUntil)) {
            bssidMatch = &entry;
        }
    }
    if (bssidMatch) {
        if (bssidMatch->status == QCARsn::Status::Selected) profile = bssidMatch->rsn;
        source = "scan-bssid";
        return bssidMatch->status;
    }
    source = "none";
    return QCARsn::Status::Missing;
}

void QCAWMI::selectJoinApCaps(const u8 *bssid, u32 channel, QCAStationManagement::HtWmmApCaps &apCaps) const
{
    apCaps = {};
    uint64_t now;
    clock_get_uptime(&now);
    const ScanSecurity *bssidMatch = nullptr;
    for (const auto &entry : fScanSecurity) {
        if (entry.validUntil <= now || memcmp(entry.bssid, bssid, sizeof(entry.bssid)) != 0) {
            continue;
        }
        if (entry.channel == channel) {
            apCaps = entry.apCaps;
            return;
        }
        if (!bssidMatch ||
            (entry.apCaps.hasVht && !bssidMatch->apCaps.hasVht) ||
            (entry.apCaps.hasVht == bssidMatch->apCaps.hasVht &&
             ((entry.apCaps.hasHt && !bssidMatch->apCaps.hasHt) ||
              (entry.apCaps.hasHt == bssidMatch->apCaps.hasHt && entry.validUntil >= bssidMatch->validUntil)))) {
            bssidMatch = &entry;
        }
    }
    if (bssidMatch) {
        apCaps = bssidMatch->apCaps;
        return;
    }
    // Cache miss: allow 20 MHz HT (and VHT on 5 GHz); AssocRsp determines final peer setup.
    apCaps.hasHt = true;
    apCaps.hasVht = QCAScanChannels::is5GHzChannel(channel) && fHwVhtCaps != 0;
}

IOReturn QCAWMI::beginStationJoin(const apple80211_assoc_data &request, u32 channel, const u8 *station)
{
    if (!fEventLock || !fPci->getHTT()) return kIOReturnNotReady;
    const u8 *bssid = request.ad_bssid.octet;
    if (!QCAScanChannels::isValidChannel(channel) || !QCAStationManagement::stationAddresses(station, bssid) ||
        !request.ad_ssid_len || request.ad_ssid_len > sizeof(fJoin.ssid)) {
        fPci->setDiagStr("QCAJoinInput", "invalid-channel-or-address");
        return kIOReturnBadArgument;
    }

    u8 firmwareAddress[6];
    fPci->getMacAddress(firmwareAddress);
    const bool privateStation = memcmp(firmwareAddress, station, sizeof(firmwareAddress)) != 0;

    const bool open = request.ad_auth_upper == APPLE80211_AUTHTYPE_NONE &&
                      !request.ad_key.key_len && !request.ad_rsn_ie_len;
    const bool wpa2 = request.ad_auth_upper == APPLE80211_AUTHTYPE_WPA2_PSK &&
                      request.ad_key.key_len == 32 &&
                      (!request.ad_rsn_ie_len || request.ad_rsn_ie[0] == 48);
    if (request.ad_auth_lower != APPLE80211_AUTHTYPE_OPEN || (!open && !wpa2)) {
        fPci->setDiagStr("QCAJoinInput", "requires-open-or-wpa2-psk");
        return kIOReturnUnsupported;
    }

    IOLockLock(fEventLock);
    if (fJoin.stage != JoinStage::Idle || fJoinNotify.resultPending ||
        fJoinNotify.connectedPending || fJoinNotify.disconnectedPending) {
        const bool needsReset = fJoin.stage == JoinStage::ResetRequired;
        IOLockUnlock(fEventLock);
        return needsReset ? kIOReturnNotReady : kIOReturnBusy;
    }
    QCARsn::Profile rsn = {};
    const char *rsnSource = "none";
    if (wpa2) {
        auto status = selectJoinRsn(bssid, channel, rsn, rsnSource);
        if (status == QCARsn::Status::Missing &&
            request.ad_rsn_ie_len > 0 &&
            request.ad_rsn_ie_len <= sizeof(request.ad_rsn_ie)) {
            status = QCARsn::selectWpa2Personal(request.ad_rsn_ie, request.ad_rsn_ie_len, rsn);
            rsnSource = "assoc-request";
        }
        fPci->setDiagStr("QCAJoinRsnSource", rsnSource);
        if (status != QCARsn::Status::Selected) {
            fPci->setDiagStr("QCAJoinInput", status == QCARsn::Status::Missing ? "ap-rsn-missing" :
                status == QCARsn::Status::Malformed ? "ap-rsn-malformed" : "ap-rsn-unsupported");
            fPci->setDiagProp("QCAJoinGroupCipher", 0);
            IOLockUnlock(fEventLock);
            return status == QCARsn::Status::Missing ? kIOReturnNotFound : kIOReturnUnsupported;
        }
    } else {
        fPci->setDiagStr("QCAJoinRsnSource", rsnSource);
    }
    fJoin = {};
    if (auto *htt = fPci->getHTT()) htt->setStationQosEnabled(false);
    fHandshake.clear();
    fWpaKeys.clear();
    QCAStationManagement::HtWmmApCaps scanApCaps = {};
    selectJoinApCaps(bssid, channel, scanApCaps);
    const auto vdevCfg = QCAJoinDiag::selectVdevChannelConfig(
        channel, fHwHtCaps, scanApCaps.hasHt, scanApCaps.allow40MHz, scanApCaps.secChanOffset,
        fHwVhtCaps, fHwVhtMcs, scanApCaps.hasVht, scanApCaps.vhtOpWidth,
        scanApCaps.vhtCenterSeg0, fHwRfChains);
    fJoin.scanApCaps = scanApCaps;
    fJoin.vdevPhyMode = vdevCfg.phyMode;
    fJoin.vdevChWidth = vdevCfg.chWidth;
    fJoin.vdevCenterFreq1 = vdevCfg.center1;
    fJoin.localHtCapInfo = vdevCfg.localHtCapInfo;
    fJoin.localVhtCapInfo = vdevCfg.localVhtCapInfo;
    fJoin.localVhtMcsMap = vdevCfg.localVhtMcsMap;
    fPci->setDiagProp("QCAJoinAttempts", ++fJoinAttemptCount);
    fPci->setDiagProp("QCAJoinHtVdevMode", fJoin.vdevPhyMode);
    fPci->setDiagProp("QCAJoinHtCapLocal", fJoin.localHtCapInfo);
    fPci->setDiagProp("QCAJoinVhtCapLocal", fJoin.localVhtCapInfo);
    fPci->setDiagProp("QCAJoinScanHasHt", scanApCaps.hasHt ? 1U : 0U);
    fPci->setDiagProp("QCAJoinScanHasVht", scanApCaps.hasVht ? 1U : 0U);
    fPci->setDiagProp("QCAJoinScanHasWmm", scanApCaps.hasWmm ? 1U : 0U);
    fLastJoinTrace.reset();
    memcpy(fJoin.station, station, sizeof(fJoin.station));
    memcpy(fJoin.bssid, bssid, sizeof(fJoin.bssid));
    memcpy(fJoin.ssid, request.ad_ssid, request.ad_ssid_len);
    fJoin.ssidLength = request.ad_ssid_len;
    fJoin.channel = channel;
    fJoin.wpa2 = wpa2;
    if (wpa2) {
        memcpy(fJoin.pmk, request.ad_key.key, sizeof(fJoin.pmk));
    }
    fJoin.rsn = rsn;
    fPci->setDiagProp("QCAJoinGroupCipher", rsn.groupCipher);
    fJoin.vdevId = privateStation ? kPrivateStationVdev : 0;
    {
        QCAJoinDiag::Token<> t;
        t.ch('A').dec(fJoinAttemptCount).ch('c').dec(channel).ch('v').dec(fJoin.vdevId);
        appendJoinTrace(t.text);
    }
    fPci->setDiagProp("QCAJoinVdevId", fJoin.vdevId);
    fPci->setDiagStr("QCAJoinAddressMode", privateStation ? "private-vdev" : "hardware-vdev");
    fPci->setDiagProp("QCAJoinChannel", channel);
    fPci->setDiagProp("QCAJoinAID", 0);
    fJoinRxCount = 0;
    fPci->setDiagProp("QCAJoinRxCount", 0);
    fPci->setDiagProp("QCAJoinEapolM1Seen", 0);
    fPci->setDiagStr("QCAJoinFirmwareStation", "not-associated");
    fPci->setDiagProp("QCAJoinPeerCount", 0);
    fPci->setDiagProp("QCAJoinAuthenticationStatus", UINT32_MAX);
    fPci->setDiagProp("QCAJoinAssociationStatus", UINT32_MAX);
    fPci->setDiagProp("QCAJoinManagementTxStatus", UINT32_MAX);
    fPci->setDiagProp("QCAJoinVdevStartStatus", UINT32_MAX);
    fPci->setDiagStr("QCAJoinInput", wpa2 ? (rsn.groupCipher == QCARsn::kTkip ? "wpa2-psk-tkip-group" : "wpa2-psk-ccmp") : "open");
    fPci->setDiagStr("QCAJoinOutcome", "pending");
    setJoinStage(JoinStage::WaitingForScan, "waiting-for-scan", 12000);
    IOLockUnlock(fEventLock);
    return kIOReturnSuccess;
}

IOReturn QCAWMI::abortStationJoin(bool voluntaryLeave)
{
    if (!fEventLock) return kIOReturnNotReady;
    IOLockLock(fEventLock);
    const JoinStage stage = fJoin.stage;
    if (stage != JoinStage::Idle && stage != JoinStage::ResetRequired) {
        fJoin.abort = true;
        if (voluntaryLeave) fJoin.voluntaryLeave = true;
        if (stage == JoinStage::Connected) {
            fJoin.unexpectedDisconnect = false;
            fJoin.disconnectReason = 3; // WLAN_REASON_DEAUTH_LEAVING
            cleanUpStationJoin(kIOReturnSuccess, "voluntary-disconnect");
        }
    }
    const JoinNotifications notify = takeJoinNotificationsLocked();
    IOLockUnlock(fEventLock);
    dispatchJoinNotifications(notify);
    if (stage == JoinStage::Idle) return kIOReturnNotFound;
    return stage == JoinStage::ResetRequired ? kIOReturnNotReady : kIOReturnSuccess;
}

u8 QCAWMI::activeStationVdevId() const
{
    if (!fEventLock) return 0;
    IOLockLock(fEventLock);
    const u8 vdev = fJoin.stage == JoinStage::Connected ? fJoin.vdevId : 0;
    IOLockUnlock(fEventLock);
    return vdev;
}

void QCAWMI::setJoinStage(JoinStage stage, const char *description, u32 timeoutMs)
{
    fJoin.stage = stage;
    if (timeoutMs) {
        clock_interval_to_deadline(timeoutMs, 1000000, &fJoin.deadline);
    } else {
        fJoin.deadline = UINT64_MAX;
    }
    fPci->setDiagStr("QCAJoinState", description);
}

void QCAWMI::finishStationJoin(IOReturn status, bool needsReset)
{
    if (auto *htt = fPci->getHTT()) htt->setStationQosEnabled(false);
    const bool wasConnected = fJoin.unexpectedDisconnect || fJoin.voluntaryLeave;
    if (wasConnected) {
        fJoinNotify.disconnectedPending = true;
        fJoinNotify.unexpectedDisconnect = fJoin.unexpectedDisconnect;
        fJoinNotify.disconnectReason = fJoin.disconnectReason;
        memcpy(fJoinNotify.bssid, fJoin.bssid, sizeof(fJoinNotify.bssid));
    } else {
        fJoinNotify.resultPending = true;
        fJoinNotify.resultAborted = fJoin.abort;
        fJoinNotify.resultStatus = status;
        memcpy(fJoinNotify.bssid, fJoin.bssid, sizeof(fJoinNotify.bssid));
    }
    fPci->setDiagProp("QCAJoinResult", static_cast<u32>(status));
    fPci->setDiagStr("QCAJoinState", needsReset ? "reset-required" : "idle");
    QCAWpa2::wipe(fJoin.pmk, sizeof(fJoin.pmk));
    QCAWpa2::wipe(fJoin.earlyM1, sizeof(fJoin.earlyM1));
    QCAWpa2::wipe(fJoin.pendingEapol, sizeof(fJoin.pendingEapol));
    QCAWpa2::wipe(fJoin.lastM2, sizeof(fJoin.lastM2));
    QCAWpa2::wipe(fJoin.rekeyM2, sizeof(fJoin.rekeyM2));
    fHandshake.clear();
    fWpaKeys.clear();
    fJoin = {};
    if (needsReset) fJoin.stage = JoinStage::ResetRequired;
}

void QCAWMI::cleanUpStationJoin(IOReturn status, const char *outcome)
{
    if (auto *htt = fPci->getHTT()) htt->setStationQosEnabled(false);
    if (fJoin.stage == JoinStage::Connected && fJoin.unexpectedDisconnect) {
        fJoinNotify.disconnectedPending = true;
        fJoinNotify.unexpectedDisconnect = true;
        fJoinNotify.disconnectReason = fJoin.disconnectReason;
        memcpy(fJoinNotify.bssid, fJoin.bssid, sizeof(fJoinNotify.bssid));
        fJoin.unexpectedDisconnect = false; // Prevent duplicate disconnect event in finishStationJoin.
    }
    QCAWpa2::wipe(fJoin.pmk, sizeof(fJoin.pmk));
    QCAWpa2::wipe(fJoin.earlyM1, sizeof(fJoin.earlyM1));
    QCAWpa2::wipe(fJoin.pendingEapol, sizeof(fJoin.pendingEapol));
    QCAWpa2::wipe(fJoin.lastM2, sizeof(fJoin.lastM2));
    QCAWpa2::wipe(fJoin.rekeyM2, sizeof(fJoin.rekeyM2));
    fJoin.pendingEapolLength = 0;
    fJoin.pendingEapolWaitingPause = false;
    fJoin.lastM2Length = 0;
    fJoin.m2RetryDue = false;
    fJoin.m2RetryCount = 0;
    fJoin.m4MsduId = 0xFFFF;
    fJoin.postM3.reset();
    fJoin.mgmtRetry.reset();
    fHandshake.clear();
    fWpaKeys.clear();
    fJoin.result = status;
    {
        QCAJoinDiag::Token<> t;
        t.str("end(").str(outcome).ch(')');
        appendJoinTrace(t.text);
    }
    fPci->setDiagStr("QCAJoinOutcome", outcome);
    if (fJoin.handshakeAttempt) {
        fPci->setDiagStr("QCAJoinHandshakeOutcome", outcome);
    }
    setJoinStage(JoinStage::Cleanup, "draining-management-tx");
}

QCAWMI::JoinNotifications QCAWMI::takeJoinNotificationsLocked()
{
    JoinNotifications out = fJoinNotify;
    fJoinNotify = {};
    return out;
}

void QCAWMI::dispatchJoinNotifications(const JoinNotifications &notify)
{
    if (notify.associatedPending) {
        fPci->notifyStationAssociated(notify.bssid, notify.assocRsnLength ? notify.assocRsn : nullptr,
                                      notify.assocRsnLength);
    }
    if (notify.connectedPending) {
        fPci->notifyStationConnected(notify.bssid, notify.ssid, notify.ssidLength, notify.channel,
                                     notify.linkRateMbps, notify.isHt, notify.isVht,
                                     notify.maxMcs, notify.bwMHz);
    }
    if (notify.disconnectedPending) {
        fPci->notifyStationDisconnected(notify.bssid, notify.disconnectReason, notify.unexpectedDisconnect);
    }
    if (notify.resultPending) {
        fPci->notifyStationJoinResult(notify.resultStatus, notify.bssid, notify.resultAborted);
    }
}

bool QCAWMI::sendInstallKeyLocked(u8 keyKind, u32 cipher, u8 keyIndex, const u8 *keyBytes, const u8 *rsc6)
{
    u8 payload[QCAWpa2KeyWire::kInstallKeySize] = {};
    size_t wireLen = 0;
    const auto kind = keyKind == 0 ? QCAWpa2KeyWire::KeyKind::Pairwise : QCAWpa2KeyWire::KeyKind::Group;
    const auto wireCipher = cipher == QCARsn::kTkip
        ? QCAWpa2KeyWire::Cipher::Tkip : QCAWpa2KeyWire::Cipher::Ccmp128;
    const bool encoded = QCAWpa2KeyWire::encodeInstallKey(
        payload, sizeof(payload), fJoin.vdevId, fJoin.bssid, kind, wireCipher, keyIndex, keyBytes,
        wireLen, kind == QCAWpa2KeyWire::KeyKind::Group ? rsc6 : nullptr);
    const bool sent = encoded && sendWmiCmd(WMI_VDEV_INSTALL_KEY_CMDID, payload, static_cast<u32>(wireLen)) == 0;
    QCAWpa2::wipe(payload, sizeof(payload));
    return sent;
}

bool QCAWMI::sendEapolEthernetLocked(const u8 *eapol, size_t eapolLength, bool noEncrypt, u16 *outMsduId)
{
    auto *htt = fPci->getHTT();
    if (!htt || !eapol || eapolLength < QCAEapolM1::kFixedKeyLength || eapolLength > 1400)
        return false;
    u8 frame[14 + 1400] = {};
    memcpy(frame, fJoin.bssid, 6);
    memcpy(frame + 6, fJoin.station, 6);
    frame[12] = 0x88;
    frame[13] = 0x8e;
    memcpy(frame + 14, eapol, eapolLength);
    const IOReturn tx = htt->transmitEthernetFrame(
        frame, static_cast<u32>(14 + eapolLength), fJoin.vdevId, noEncrypt, outMsduId);
    QCAWpa2::wipe(frame, 14 + eapolLength);
    return tx == kIOReturnSuccess;
}

bool QCAWMI::sendHandshakeEapolNowLocked(const u8 *eapol, size_t eapolLength, bool isM4, const char *tracePrefix)
{
    u16 msduId = 0xFFFF;
    const bool sent = sendEapolEthernetLocked(eapol, eapolLength, true, &msduId);
    QCAWpa2::wipe(fJoin.pendingEapol, sizeof(fJoin.pendingEapol));
    fJoin.pendingEapolLength = 0;
    fJoin.pendingEapolWaitingPause = false;
    if (!sent) return false;
    if (isM4) fJoin.m4MsduId = msduId;
    else fJoin.m2MsduId = msduId;
    fPci->setDiagStr("QCAJoinFirmwareStation", isM4 ? "eapol-m4-sent" : "eapol-m2-sent");
    QCAJoinDiag::Token<> t;
    t.str(tracePrefix).hex(msduId);
    appendJoinTrace(t.text);
    return true;
}

bool QCAWMI::sendOrDeferEapolLocked(const u8 *eapol, size_t eapolLength, bool isM4)
{
    if (!eapol || !eapolLength || eapolLength > sizeof(fJoin.pendingEapol))
        return false;
    if (fTxPause.isPaused(fJoin.vdevId)) {
        memcpy(fJoin.pendingEapol, eapol, eapolLength);
        fJoin.pendingEapolLength = static_cast<u16>(eapolLength);
        fJoin.pendingEapolIsM4 = isM4;
        fJoin.pendingEapolWaitingPause = true;
        fPci->setDiagStr("QCAJoinFirmwareStation", isM4 ? "eapol-m4-paused" : "eapol-m2-paused");
        appendJoinTrace(isM4 ? "m4w" : "m2w");
        return true;
    }
    return sendHandshakeEapolNowLocked(eapol, eapolLength, isM4, isM4 ? "m4#" : "m2#");
}

bool QCAWMI::authorizeStationPortLocked()
{
    u8 payload[QCAWpa2KeyWire::kPeerAuthorizationSize] = {};
    if (!QCAWpa2KeyWire::encodePeerAuthorization(payload, sizeof(payload), fJoin.vdevId, fJoin.bssid, true) ||
        sendWmiCmd(WMI_PEER_SET_PARAM_CMDID, payload, sizeof(payload)) != 0 ||
        sendWmiEcho(++fJoinEchoCookie) != 0) {
        return false;
    }
    setJoinStage(JoinStage::AwaitConnectEcho, "awaiting-port-authorize-echo");
    return true;
}

void QCAWMI::advancePostM3AuthorizationLocked()
{
    if (!authorizeStationPortLocked()) {
        cleanUpStationJoin(kIOReturnIOError, "peer-authorize-send-failed");
    } else {
        fJoin.postM3.reset();
        fPci->setDiagStr("QCAJoinFirmwareStation", "awaiting-port-authorize");
    }
}

bool QCAWMI::handleEapolMessage1Locked(const u8 *eapol, size_t length)
{
    if (!QCAEapolM1::isKeyMessage1(eapol, length))
        return false;
    appendJoinTrace("m1");
    fJoin.eapolM1Seen = true;
    fPci->setDiagProp("QCAJoinEapolM1Seen", 1);
    fPci->setDiagProp("QCAJoinEapolM1Count", ++fEapolM1Count);

    // If AP resends M1 (new replay counter) after M2 loss, restart cleanly with a fresh SNonce.
    if (fJoin.stage == JoinStage::AwaitEapolM3) {
        if (memcmp(eapol + 9, fJoin.lastM1Replay, 8) <= 0)
            return false;
        fHandshake.clear();
    }

    uint8_t snonce[32] = {};
    QCAKernelCrypto::generateSNonce(snonce);
    uint8_t m2[QCAWpa2::Handshake::kMessage2Size] = {};
    size_t m2Len = 0;
    const bool ok = fHandshake.begin(QCAKernelCrypto::provider, fJoin.pmk, fJoin.station, fJoin.bssid,
                                     fJoin.rsn, snonce, eapol, length, m2, sizeof(m2), m2Len);
    QCAWpa2::wipe(snonce, sizeof(snonce));
    if (!ok) {
        QCAWpa2::wipe(m2, sizeof(m2));
        cleanUpStationJoin(kIOReturnError, "eapol-m2-build-failed");
        return false;
    }

    memcpy(fJoin.lastM1Replay, eapol + 9, sizeof(fJoin.lastM1Replay));
    fJoin.m2RetryDue = false;
    fJoin.m2RetryCount = 0;
    fJoin.m2MsduId = 0xFFFF;
    fJoin.unmatchedRxTraced = false;
    if (m2Len <= sizeof(fJoin.lastM2)) {
        memcpy(fJoin.lastM2, m2, m2Len);
        fJoin.lastM2Length = static_cast<u16>(m2Len);
    } else {
        fJoin.lastM2Length = 0;
    }
    const bool sent = sendOrDeferEapolLocked(m2, m2Len, false);
    QCAWpa2::wipe(m2, sizeof(m2));
    if (!sent) {
        cleanUpStationJoin(kIOReturnIOError, "eapol-m2-tx-failed");
        return false;
    }
    setJoinStage(JoinStage::AwaitEapolM3, "awaiting-eapol-m3", 5000);
    return true;
}

bool QCAWMI::handleEapolMessage3Locked(const u8 *eapol, size_t length, QCAWpa2::FinishError *error)
{
    u8 m4[QCAWpa2::Handshake::kMessage4Size] = {};
    size_t m4Len = 0;
    if (!fHandshake.finish(QCAKernelCrypto::provider, eapol, length, fWpaKeys,
                           m4, sizeof(m4), m4Len, error)) {
        QCAWpa2::wipe(m4, sizeof(m4));
        return false;
    }
    QCAWpa2::wipe(fJoin.lastM2, sizeof(fJoin.lastM2));
    fJoin.lastM2Length = 0;
    fJoin.m2RetryDue = false;
    fJoin.m2RetryCount = 0;
    fJoin.m2MsduId = 0xFFFF;
    fJoin.unmatchedRxTraced = false;
    appendJoinTrace("m3");
    // Queue unencrypted EAPOL M4 (HTT_DESC_NO_ENCRYPT keeps M4 plaintext), then install PTK
    // immediately (matching wpa_supplicant/ath10k) so firmware does not stall M4 awaiting keys.
    const bool sent = sendOrDeferEapolLocked(m4, m4Len, true);
    QCAWpa2::wipe(m4, sizeof(m4));
    if (!sent) {
        cleanUpStationJoin(kIOReturnIOError, "eapol-m4-tx-failed");
        return false;
    }
    QCAWpa2::wipe(fJoin.pmk, sizeof(fJoin.pmk));
    if (!sendInstallKeyLocked(0, QCARsn::kCcmp128, 0, fWpaKeys.pairwise, nullptr)) {
        cleanUpStationJoin(kIOReturnIOError, "ptk-install-send-failed");
        return false;
    }
    appendJoinTrace("pk");
    fJoin.postM3.begin();
    fPci->setDiagStr("QCAJoinFirmwareStation", "awaiting-ptk-sec-ind");
    setJoinStage(JoinStage::AwaitPairwiseSecInd, "awaiting-ptk-sec-ind", 5000);
    return true;
}

bool QCAWMI::handleGroupRekeyLocked(const u8 *eapol, size_t length)
{
    size_t m2Len = 0;
    if (!QCAWpa2::Handshake::processGroupRekey(QCAKernelCrypto::provider, eapol, length, fWpaKeys,
                                                fJoin.rekeyM2, sizeof(fJoin.rekeyM2), m2Len)) {
        return false;
    }
    fJoin.rekeyM2Length = m2Len;
    if (!sendInstallKeyLocked(1, fWpaKeys.groupCipher, fWpaKeys.groupIndex,
                              fWpaKeys.group, fWpaKeys.groupRsc)) {
        QCAWpa2::wipe(fJoin.rekeyM2, sizeof(fJoin.rekeyM2));
        fJoin.rekeyM2Length = 0;
        return false;
    }
    fJoin.rekeyAwaitingSecInd = true;
    return true;
}

void QCAWMI::transmitJoinFrame(bool association, bool isRetry)
{
    const size_t rsnLength = fJoin.rsn.groupCipher ? sizeof(fJoin.rsn.associationIE) : 0;
    const bool fiveGHz = QCAScanChannels::is5GHzChannel(fJoin.channel);
    u8 htCap[QCAStationManagement::kHtCapElementSize] = {};
    const size_t htCapLength = (association && fJoin.localHtCapInfo)
        ? QCAStationManagement::buildHtCapabilities(htCap, sizeof(htCap), fJoin.localHtCapInfo)
        : 0;
    u8 vhtCap[QCAStationManagement::kVhtCapElementSize] = {};
    const size_t vhtCapLength = (association && fiveGHz && fJoin.localVhtCapInfo)
        ? QCAStationManagement::buildVhtCapabilities(vhtCap, sizeof(vhtCap),
                                                     fJoin.localVhtCapInfo, fJoin.localVhtMcsMap)
        : 0;
    const bool includeWmm = association && (htCapLength != 0 || fJoin.scanApCaps.hasWmm);
    u8 frame[256] = {};
    const u16 sequence = fJoinSequence++;
    const size_t length = association
        ? QCAStationManagement::buildAssociation(frame, sizeof(frame), fJoin.station, fJoin.bssid,
              sequence, fJoin.ssid, fJoin.ssidLength, fJoin.rsn.associationIE, rsnLength,
              htCapLength ? htCap : nullptr, htCapLength, includeWmm, fiveGHz,
              vhtCapLength ? vhtCap : nullptr, vhtCapLength)
        : QCAStationManagement::buildAuthentication(frame, sizeof(frame), fJoin.station,
                                                  fJoin.bssid, sequence);
    fPci->setDiagProp("QCAJoinManagementTxStatus", UINT32_MAX);
    const IOReturn status = length
        ? fPci->getHTT()->transmitStationManagement(frame, static_cast<u32>(length), fJoin.vdevId)
        : kIOReturnBadArgument;
    if (status != kIOReturnSuccess) {
        appendJoinTrace(association ? "as-err" : "au-err");
        cleanUpStationJoin(status, association ? "association-tx-failed" : "authentication-tx-failed");
        return;
    }

    uint64_t retryAt = 0;
    clock_interval_to_deadline(association ? 800 : 400, 1000000, &retryAt);
    if (!isRetry) {
        fJoin.mgmtRetry.start(retryAt, association ? 2 : 4);
        appendJoinTrace(association ? "as" : "au");
        setJoinStage(association ? JoinStage::Associating : JoinStage::Authenticating,
                     association ? "awaiting-association-reply" : "awaiting-authentication-reply");
    } else {
        fJoin.mgmtRetry.onRetrySent(retryAt);
        QCAJoinDiag::Token<> t;
        t.str(association ? "asr" : "aur").dec(fJoin.mgmtRetry.attempts);
        appendJoinTrace(t.text);
    }
}

void QCAWMI::processStationPeerEvent(const u8 *message, u32 length)
{
    if (length < 4 || !fEventLock) return;
    const bool mapping = message[0] == 3;
    if (mapping && length < 12) return;
    const u16 id = QCAStationManagement::read16(message + 2);
    if (id >= 2048) return;

    IOLockLock(fEventLock);
    if (fJoin.peerCreateIssued) {
        u32 &word = fJoin.peerIds[id / 32];
        const u32 mask = 1U << (id % 32);
        const bool wasMapped = (word & mask) != 0;
        const bool ownMapping = mapping && message[1] == fJoin.vdevId &&
                                memcmp(message + 4, fJoin.bssid, 6) == 0;
        if (ownMapping && !wasMapped) {
            word |= mask;
            ++fJoin.peerCount;
            appendJoinTrace("pm+");
        } else if (!ownMapping && wasMapped) {
            word &= ~mask;
            --fJoin.peerCount;
            appendJoinTrace("pm-");
        }
        fPci->setDiagProp("QCAJoinPeerCount", fJoin.peerCount);
    }
    IOLockUnlock(fEventLock);
}

void QCAWMI::processStationSecurityIndication(const u8 *message, u32 length)
{
    QCAWpa2KeyWire::SecurityIndication ind = {};
    if (!fEventLock || !QCAWpa2KeyWire::parseSecurityIndication(message, length, ind))
        return;

    IOLockLock(fEventLock);
    const bool peerMapped = ind.peerId < 2048 &&
        (fJoin.peerIds[ind.peerId / 32] & (1U << (ind.peerId % 32))) != 0;
    if (peerMapped && !fJoin.abort) {
        const auto expectedGroupCipher = fWpaKeys.groupCipher == QCARsn::kTkip
            ? QCAWpa2KeyWire::Cipher::Tkip : QCAWpa2KeyWire::Cipher::Ccmp128;
        if (fJoin.postM3.active &&
            ind.kind == QCAWpa2KeyWire::KeyKind::Pairwise &&
            ind.cipher == QCAWpa2KeyWire::Cipher::Ccmp128 &&
            fJoin.postM3.onPairwiseInstalled()) {
            appendJoinTrace("ps");
            if (!sendInstallKeyLocked(1, fWpaKeys.groupCipher, fWpaKeys.groupIndex,
                                      fWpaKeys.group, fWpaKeys.groupRsc)) {
                cleanUpStationJoin(kIOReturnIOError, "gtk-install-send-failed");
            } else {
                appendJoinTrace("gk");
                fPci->setDiagStr("QCAJoinFirmwareStation", "awaiting-gtk-sec-ind");
                setJoinStage(JoinStage::AwaitGroupSecInd, "awaiting-gtk-sec-ind", 5000);
            }
        } else if (fJoin.postM3.active &&
                   fJoin.postM3.ptkInstalled && !fJoin.postM3.gtkInstalled &&
                   ind.kind == QCAWpa2KeyWire::KeyKind::Group &&
                   ind.cipher == expectedGroupCipher) {
            appendJoinTrace("gs");
            if (fJoin.postM3.onGroupInstalled()) {
                advancePostM3AuthorizationLocked();
            } else {
                fPci->setDiagStr("QCAJoinFirmwareStation", "awaiting-eapol-m4-tx");
                setJoinStage(JoinStage::AwaitEapolM4Tx, "awaiting-eapol-m4-tx", 5000);
            }
        } else if (fJoin.stage == JoinStage::Connected && fJoin.rekeyAwaitingSecInd &&
                   ind.kind == QCAWpa2KeyWire::KeyKind::Group &&
                   ind.cipher == expectedGroupCipher) {
            fJoin.rekeyAwaitingSecInd = false;
            (void)sendEapolEthernetLocked(fJoin.rekeyM2, fJoin.rekeyM2Length, false, nullptr);
            QCAWpa2::wipe(fJoin.rekeyM2, sizeof(fJoin.rekeyM2));
            fJoin.rekeyM2Length = 0;
        }
    }
    const JoinNotifications notify = takeJoinNotificationsLocked();
    IOLockUnlock(fEventLock);
    dispatchJoinNotifications(notify);
}

bool QCAWMI::processStationData(const QCAHTTRx::Payload &payload)
{
    if (payload.peer >= 2048 || !fEventLock) return false;
    IOLockLock(fEventLock);
    bool deliverToNetwork = false;
    const bool peerMapped = fJoin.peerCreateIssued && payload.vdev == fJoin.vdevId &&
        (fJoin.peerIds[payload.peer / 32] & (1U << (payload.peer % 32))) != 0;

    if (peerMapped && !fJoin.abort) {
        const auto format = (payload.format == QCAHTTRx::Decap::NativeWifi && payload.isFirstMsdu)
            ? QCAEapolM1::LinkFormat::NativeWifi : QCAEapolM1::LinkFormat::Ethernet;
        if (fJoin.stage == JoinStage::Connected) {
            QCAEapolM1::KeyFrameView kf;
            if (QCAEapolM1::readKeyFrame(payload.bytes, payload.length, format,
                                         fJoin.station, fJoin.bssid, kf, payload.encrypted)) {
                if (fJoin.wpa2) (void)handleGroupRekeyLocked(kf.bytes, kf.length);
            } else if (QCAEapolM1::readKeyFrame(payload.bytes, payload.length, format,
                                                fJoin.station, fJoin.bssid, kf, true)) {
                if (fJoin.wpa2) (void)handleGroupRekeyLocked(kf.bytes, kf.length);
            } else {
                deliverToNetwork = true;
            }
        } else if (fJoin.wpa2) {
            const bool activeHandshake =
                fJoin.stage == JoinStage::ConfigureFirmware ||
                fJoin.stage == JoinStage::AwaitStationEcho ||
                fJoin.stage == JoinStage::AwaitEapolM1 ||
                fJoin.stage == JoinStage::AwaitEapolM3;
            if (activeHandshake) {
                fPci->setDiagProp("QCAJoinRxCount", ++fJoinRxCount);
                QCAEapolM1::KeyFrameView kf;
                if (QCAEapolM1::readKeyFrame(payload.bytes, payload.length, format,
                                             fJoin.station, fJoin.bssid, kf, false)) {
                    if (fJoin.stage == JoinStage::ConfigureFirmware ||
                        fJoin.stage == JoinStage::AwaitStationEcho) {
                        if (QCAEapolM1::isKeyMessage1(kf.bytes, kf.length) &&
                            kf.length <= sizeof(fJoin.earlyM1)) {
                            memcpy(fJoin.earlyM1, kf.bytes, kf.length);
                            fJoin.earlyM1Length = static_cast<u16>(kf.length);
                            fJoin.eapolM1Seen = true;
                            fPci->setDiagProp("QCAJoinEapolM1Seen", 1);
                            fPci->setDiagProp("QCAJoinEapolM1Count", ++fEapolM1Count);
                        }
                    } else if (fJoin.stage == JoinStage::AwaitEapolM1) {
                        (void)handleEapolMessage1Locked(kf.bytes, kf.length);
                    } else if (fJoin.stage == JoinStage::AwaitEapolM3) {
                        QCAWpa2::FinishError err = QCAWpa2::FinishError::None;
                        if (!handleEapolMessage3Locked(kf.bytes, kf.length, &err)) {
                            if (QCAEapolM1::isKeyMessage1(kf.bytes, kf.length)) {
                                (void)handleEapolMessage1Locked(kf.bytes, kf.length);
                            } else {
                                QCAJoinDiag::Token<> t;
                                t.str("m3!").str(QCAWpa2::finishErrorCode(err))
                                    .ch(':').hex(QCAEapolM1::readBe16(kf.bytes + 5));
                                appendJoinTrace(t.text);
                            }
                        }
                    }
                } else if (!fJoin.unmatchedRxTraced &&
                           (fJoin.stage == JoinStage::AwaitEapolM1 || fJoin.stage == JoinStage::AwaitEapolM3)) {
                    fJoin.unmatchedRxTraced = true;
                    if (payload.encrypted &&
                        QCAEapolM1::readKeyFrame(payload.bytes, payload.length, format,
                                                 fJoin.station, fJoin.bssid, kf, true)) {
                        appendJoinTrace("ekp");
                    } else {
                        QCAJoinDiag::Token<> t;
                        t.str("rx?").dec(payload.length)
                            .ch(format == QCAEapolM1::LinkFormat::NativeWifi ? 'n' : 'e');
                        appendJoinTrace(t.text);
                    }
                }
            }
        }
    }
    const JoinNotifications notify = takeJoinNotificationsLocked();
    IOLockUnlock(fEventLock);
    dispatchJoinNotifications(notify);
    return deliverToNetwork;
}

void QCAWMI::notifyDataTxComplete(u16 msduId, u8 txStatus)
{
    if (!fEventLock) return;
    IOLockLock(fEventLock);
    if (fJoin.stage != JoinStage::Idle && fJoin.stage != JoinStage::ResetRequired) {
        QCAJoinDiag::Token<> t;
        t.str("dc").hex(msduId).ch('=').dec(txStatus);
        appendJoinTrace(t.text);
    }
    if (fJoin.stage == JoinStage::AwaitEapolM3 && !fJoin.abort && msduId == fJoin.m2MsduId) {
        fJoin.m2MsduId = 0xFFFF;
        if (txStatus == 0) {
            fJoin.m2RetryDue = false;
            QCAWpa2::wipe(fJoin.lastM2, sizeof(fJoin.lastM2));
            fJoin.lastM2Length = 0;
        } else if (fJoin.lastM2Length && fJoin.m2RetryCount < 3) {
            clock_interval_to_deadline(150, 1000000, &fJoin.m2RetryAt);
            fJoin.m2RetryDue = true;
        }
    }
    if (fJoin.postM3.active && !fJoin.abort && msduId != 0xFFFF && msduId == fJoin.m4MsduId) {
        fJoin.m4MsduId = 0xFFFF;
        if (txStatus != 0) {
            cleanUpStationJoin(kIOReturnIOError, "eapol-m4-tx-failed");
        } else if (fJoin.postM3.onM4Acked()) {
            advancePostM3AuthorizationLocked();
        }
    }
    const JoinNotifications notify = takeJoinNotificationsLocked();
    IOLockUnlock(fEventLock);
    dispatchJoinNotifications(notify);
}

void QCAWMI::notifyManagementTxComplete(u32 id, u32 status)
{
    if (!fEventLock) return;
    IOLockLock(fEventLock);
    if (fJoin.stage != JoinStage::Idle && fJoin.stage != JoinStage::ResetRequired) {
        QCAJoinDiag::Token<> t;
        t.str("mt").hex(id).ch('=').dec(status);
        appendJoinTrace(t.text);
        if (status != 0 && fJoin.stage == JoinStage::Authenticating && !fJoin.abort) {
            fJoin.mgmtRetry.onTxFailed();
        }
    }
    IOLockUnlock(fEventLock);
}

void QCAWMI::appendJoinTrace(const char *token)
{
    if (!token || !token[0]) return;
    fLastJoinTrace.append(token);
    fPci->setDiagStr("QCAJoinTrace", fLastJoinTrace.text);
    if (fJoinAttemptCount <= 2) {
        fFirstJoinTrace.append(token);
        fPci->setDiagStr("QCAJoinFirstTrace", fFirstJoinTrace.text);
    }
    if (fJoin.handshakeAttempt) {
        fHandshakeTrace.append(token);
        fPci->setDiagStr("QCAJoinHandshakeTrace", fHandshakeTrace.text);
    }
}

bool QCAWMI::startConfiguredVdevLocked()
{
    if (!configureStationVdev(fJoin.vdevId, false)) {
        appendJoinTrace("cfg-err");
        fPci->setDiagStr("QCAJoinOutcome", "station-vdev-config-failed");
        finishStationJoin(kIOReturnIOError, true);
        return false;
    }
    {
        QCAJoinDiag::Token<> t;
        t.str("vs").dec(fJoin.vdevPhyMode);
        appendJoinTrace(t.text);
    }
    const bool allowHt = (fJoin.localHtCapInfo != 0);
    const bool allowVht = QCAScanChannels::is5GHzChannel(fJoin.channel) && (fJoin.localVhtCapInfo != 0);
    if (sendVdevStart(fJoin.vdevId, fJoin.channel, fJoin.vdevChWidth, fJoin.ssid, fJoin.ssidLength,
                      fJoin.vdevPhyMode, fJoin.vdevCenterFreq1, allowHt, allowVht) != 0) {
        appendJoinTrace("vs-err");
        fPci->setDiagStr("QCAJoinOutcome", "vdev-start-send-failed");
        finishStationJoin(kIOReturnIOError, true);
        return false;
    }
    setJoinStage(JoinStage::Starting, "awaiting-vdev-start");
    return true;
}

void QCAWMI::handleFirmwareCrash()
{
    if (!fEventLock) return;
    IOLockLock(fEventLock);
    const JoinStage stage = fJoin.stage;
    const char *stageDesc = stage == JoinStage::Idle ? "idle" :
        stage == JoinStage::WaitingForScan ? "waiting-for-scan" :
        stage == JoinStage::ResettingVdev ? "resetting-hardware-vdev" :
        stage == JoinStage::Starting ? "starting" :
        stage == JoinStage::MappingPeer ? "mapping-peer" :
        stage == JoinStage::Authenticating ? "authenticating" :
        stage == JoinStage::SendAssociation ? "send-association" :
        stage == JoinStage::Associating ? "associating" :
        stage == JoinStage::ConfigureFirmware ? "configure-firmware" :
        stage == JoinStage::AwaitStationEcho ? "awaiting-firmware-station" :
        stage == JoinStage::AwaitEapolM1 ? "awaiting-eapol-m1" :
        stage == JoinStage::AwaitEapolM3 ? "awaiting-eapol-m3" :
        stage == JoinStage::AwaitEapolM4Tx ? "awaiting-eapol-m4-tx" :
        stage == JoinStage::AwaitPairwiseSecInd ? "awaiting-ptk-sec-ind" :
        stage == JoinStage::AwaitGroupSecInd ? "awaiting-gtk-sec-ind" :
        stage == JoinStage::AwaitConnectEcho ? "awaiting-port-authorize-echo" :
        stage == JoinStage::Connected ? "connected" :
        stage == JoinStage::Cleanup ? "cleanup" :
        stage == JoinStage::DeletingPeer ? "deleting-peer" :
        stage == JoinStage::Stopping ? "stopping" :
        stage == JoinStage::DeletingVdev ? "deleting-vdev" : "reset-required";
    fPci->setDiagStr("QCAJoinCrashStage", stageDesc);
    const bool scanActive = (fScanId != 0);
    if (scanActive) {
        fScanId = 0;
        fScanVdevId = 0;
        fScanAbortRequested = false;
        fScanStateUnconfirmed = true;
    }
    if (stage != JoinStage::Idle && stage != JoinStage::ResetRequired) {
        if (stage == JoinStage::Connected) {
            fJoin.unexpectedDisconnect = true;
            fJoin.disconnectReason = 1; // WLAN_REASON_UNSPECIFIED
        }
        fPci->setDiagStr("QCAJoinOutcome", "firmware-crashed");
        fPci->setDiagStr("QCAJoinCleanup", "skipped-fw-crashed");
        finishStationJoin(kIOReturnError, true);
    } else {
        fJoin.stage = JoinStage::ResetRequired;
        fPci->setDiagStr("QCAJoinState", "reset-required");
    }
    const JoinNotifications notify = takeJoinNotificationsLocked();
    IOLockUnlock(fEventLock);
    if (scanActive) {
        fPci->notifyScanComplete(kIOReturnError);
    }
    dispatchJoinNotifications(notify);
}

bool QCAWMI::configureStationFirmware()
{
    const bool apWmm = fJoin.assocApCaps.hasWmm || fJoin.scanApCaps.hasWmm;
    const bool fiveGHz = QCAScanChannels::is5GHzChannel(fJoin.channel);
    QCAJoinDiag::VdevChannelConfig vdevCfg = {};
    vdevCfg.fiveGHz = fiveGHz;
    vdevCfg.freq = QCAScanChannels::channelToFrequency(fJoin.channel);
    vdevCfg.center1 = fJoin.vdevCenterFreq1;
    vdevCfg.chWidth = fJoin.vdevChWidth;
    vdevCfg.phyMode = fJoin.vdevPhyMode;
    vdevCfg.localHtCapInfo = fJoin.localHtCapInfo;
    vdevCfg.localVhtCapInfo = fJoin.localVhtCapInfo;
    vdevCfg.localVhtMcsMap = fJoin.localVhtMcsMap;
    vdevCfg.allowHt = (fJoin.localHtCapInfo != 0);
    vdevCfg.allowVht = fiveGHz && (fJoin.localVhtCapInfo != 0);
    const auto peerCfg = QCAJoinDiag::negotiatePeerConfig(
        vdevCfg, fHwHtCaps, fJoin.rsn.groupCipher != 0, apWmm, fJoin.assocApCaps.hasHt,
        fJoin.assocApCaps.htCapInfo, fJoin.assocApCaps.ampduParams,
        fJoin.assocApCaps.mcsRxMask[0], fJoin.assocApCaps.hasVht,
        fJoin.assocApCaps.vhtCapInfo, fJoin.assocApCaps.vhtRxMcsMap,
        fJoin.assocApCaps.vhtTxMcsMap);
    fJoin.isHt = peerCfg.isHt;
    fJoin.isVht = peerCfg.isVht;
    fJoin.isQos = peerCfg.isQos;
    fJoin.maxMcs = peerCfg.maxMcs;
    fJoin.bwMHz = peerCfg.bwMHz;
    fJoin.linkRateMbps = peerCfg.linkRateMbps;
    if (auto *htt = fPci->getHTT()) {
        htt->setStationQosEnabled(peerCfg.isQos);
    }
    fPci->setDiagProp("QCAJoinPeerFlags", peerCfg.peerFlags);
    fPci->setDiagProp("QCAJoinPeerPhyMode", peerCfg.phyMode);
    fPci->setDiagProp("QCAJoinPeerHtCaps", peerCfg.peerHtCaps);
    fPci->setDiagProp("QCAJoinPeerVhtCaps", peerCfg.peerVhtCaps);
    fPci->setDiagProp("QCAJoinPeerVhtMcsMap", peerCfg.isVht ? peerCfg.vhtRxMcsMap : 0xffffU);
    fPci->setDiagProp("QCAJoinPeerRateCaps", peerCfg.rateCaps);
    fPci->setDiagProp("QCAJoinPeerMaxMpdu", peerCfg.maxMpdu);
    fPci->setDiagProp("QCAJoinPeerMpduDensity", peerCfg.mpduDensity);
    fPci->setDiagProp("QCAJoinPeerHtRates", peerCfg.htRateCount);
    fPci->setDiagProp("QCAJoinLinkRateMbps", peerCfg.linkRateMbps);

    WmiPeerAssoc command = {};
    memcpy(command.mac.address, fJoin.bssid, sizeof(fJoin.bssid));
    command.vdevId = cpu_to_le32(fJoin.vdevId);
    command.newAssociation = cpu_to_le32(1);
    command.associationId = cpu_to_le32(fJoin.aid);
    command.flags = cpu_to_le32(peerCfg.peerFlags);
    command.caps = cpu_to_le32(fJoin.apCapabilities);
    command.listenInterval = cpu_to_le32(1);
    command.htCaps = cpu_to_le32(peerCfg.peerHtCaps);
    command.maxMpdu = cpu_to_le32(peerCfg.maxMpdu);
    command.mpduDensity = cpu_to_le32(peerCfg.mpduDensity);
    command.rateCaps = cpu_to_le32(peerCfg.rateCaps);
    command.nss = cpu_to_le32(1);
    command.vhtCaps = cpu_to_le32(peerCfg.peerVhtCaps);
    command.phyMode = cpu_to_le32(peerCfg.phyMode);
    command.numLegacyRates = cpu_to_le32(fJoin.legacyRates.count);
    command.numHtRates = cpu_to_le32(peerCfg.htRateCount);
    WmiVhtRates vht = {};
    if (peerCfg.isVht) {
        vht.rxMcsSet = cpu_to_le32(peerCfg.vhtRxMcsMap);
        vht.txMcsSet = cpu_to_le32(peerCfg.vhtTxMcsMap);
    }
    constexpr size_t kPaddedRates = (sizeof(fJoin.legacyRates.rates) + 3) & ~3U;
    u8 rates[kPaddedRates] = {};
    memcpy(rates, fJoin.legacyRates.rates, fJoin.legacyRates.count);
    constexpr size_t kPaddedHtRates = (sizeof(peerCfg.htRates) + 3) & ~3U;
    u8 htRates[kPaddedHtRates] = {};
    const u16 htRatesLen = static_cast<u16>((peerCfg.htRateCount + 3U) & ~3U);
    if (peerCfg.htRateCount) {
        memcpy(htRates, peerCfg.htRates, peerCfg.htRateCount);
    }
    u8 payload[sizeof(WmiTlvHeader) * 4 + sizeof(command) + sizeof(rates) + sizeof(htRates) + sizeof(vht)];
    u32 offset = 0;
    appendTlv(payload, &offset, TAG_STRUCT_PEER_ASSOC, &command, sizeof(command));
    appendTlv(payload, &offset, TAG_ARRAY_BYTE, rates, (fJoin.legacyRates.count + 3U) & ~3U);
    appendTlv(payload, &offset, TAG_ARRAY_BYTE, htRatesLen ? htRates : nullptr, htRatesLen);
    appendTlv(payload, &offset, TAG_STRUCT_VHT_RATE_SET, &vht, sizeof(vht));
    if (sendWmiCmd(WMI_PEER_ASSOC_CMDID, payload, offset) != 0) {
        fPci->setDiagStr("QCAJoinFirmwareStation", "peer-assoc-send-failed");
        return false;
    }

    if (!QCAWpa2KeyWire::encodePeerAuthorization(payload, sizeof(payload), fJoin.vdevId, fJoin.bssid, false) ||
        sendWmiCmd(WMI_PEER_SET_PARAM_CMDID, payload, QCAWpa2KeyWire::kPeerAuthorizationSize) != 0) {
        fPci->setDiagStr("QCAJoinFirmwareStation", "peer-close-port-send-failed");
        return false;
    }

    WmiVdevUp up = {cpu_to_le32(fJoin.vdevId), cpu_to_le32(fJoin.aid), {}};
    memcpy(up.bssid.address, fJoin.bssid, sizeof(fJoin.bssid));
    offset = 0;
    appendTlv(payload, &offset, TAG_STRUCT_VDEV_UP, &up, sizeof(up));
    fJoin.vdevUpAttempted = true;
    if (sendWmiCmd(WMI_VDEV_UP_CMDID, payload, offset) != 0) {
        fPci->setDiagStr("QCAJoinFirmwareStation", "vdev-up-send-failed");
        return false;
    }
    if (!QCAWpa2KeyWire::encodePeerParam(payload, sizeof(payload), fJoin.vdevId, fJoin.bssid,
                                         WMI_PEER_DUMMY_VAR, 1) ||
        sendWmiCmd(WMI_PEER_SET_PARAM_CMDID, payload, QCAWpa2KeyWire::kPeerAuthorizationSize) != 0) {
        fPci->setDiagStr("QCAJoinFirmwareStation", "peer-dummy-var-send-failed");
        fPci->setDiagStr("QCAJoinDummyVar", "send-failed");
        return false;
    }
    fPci->setDiagStr("QCAJoinDummyVar", "sent");
    appendJoinTrace("cf");
    if (peerCfg.isVht) {
        QCAJoinDiag::Token<> vhtTok;
        vhtTok.str("vht").dec(peerCfg.bwMHz).ch('m').dec(peerCfg.maxMcs);
        appendJoinTrace(vhtTok.text);
    } else if (peerCfg.isHt) {
        QCAJoinDiag::Token<> htTok;
        htTok.str("ht").dec(peerCfg.bwMHz).ch('m').dec(peerCfg.maxMcs);
        appendJoinTrace(htTok.text);
    }
    if (sendWmiEcho(++fJoinEchoCookie) != 0) {
        fPci->setDiagStr("QCAJoinFirmwareStation", "echo-send-failed");
        return false;
    }
    fPci->setDiagStr("QCAJoinFirmwareStation", "awaiting-echo");
    setJoinStage(JoinStage::AwaitStationEcho, "awaiting-firmware-station");
    return true;
}

int QCAWMI::sendVdevDown(u8 vdevId)
{
    const __le32 id = cpu_to_le32(vdevId);
    u8 payload[sizeof(WmiTlvHeader) + sizeof(id)];
    u32 offset = 0;
    appendTlv(payload, &offset, TAG_STRUCT_VDEV_DOWN, &id, sizeof(id));
    return sendWmiCmd(WMI_VDEV_DOWN_CMDID, payload, offset);
}

static const u8 *joinEventFields(const u8 *event, u32 length, u16 tag, u16 minimumLength)
{
    for (u32 offset = sizeof(__le32); offset + sizeof(WmiTlvHeader) <= length;) {
        WmiTlvHeader header;
        memcpy(&header, event + offset, sizeof(header));
        offset += sizeof(header);
        const u16 size = le16_to_cpu(header.len);
        if (size > length - offset) return nullptr;
        if (le16_to_cpu(header.tag) == tag && size >= minimumLength) return event + offset;
        offset += size;
    }
    return nullptr;
}

void QCAWMI::processJoinEvent(u32 eventId, const u8 *event, u32 length)
{
    if (eventId == WMI_ECHO_ID &&
        (fJoin.stage == JoinStage::AwaitStationEcho || fJoin.stage == JoinStage::AwaitConnectEcho)) {
        const u8 *echo = joinEventFields(event, length, TAG_STRUCT_ECHO_EVENT, sizeof(__le32));
        if (echo && readLE32(echo) == fJoinEchoCookie) {
            if (fJoin.stage == JoinStage::AwaitStationEcho) {
                if (!fJoin.wpa2) {
                    if (!authorizeStationPortLocked()) {
                        cleanUpStationJoin(kIOReturnIOError, "open-authorize-send-failed");
                    } else {
                        fPci->setDiagStr("QCAJoinFirmwareStation", "open-authorizing-port");
                    }
                } else if (fJoin.earlyM1Length) {
                    const u16 earlyLen = fJoin.earlyM1Length;
                    u8 earlyBuf[sizeof(fJoin.earlyM1)] = {};
                    memcpy(earlyBuf, fJoin.earlyM1, earlyLen);
                    QCAWpa2::wipe(fJoin.earlyM1, sizeof(fJoin.earlyM1));
                    fJoin.earlyM1Length = 0;
                    setJoinStage(JoinStage::AwaitEapolM1, "awaiting-eapol-m1", 5000);
                    (void)handleEapolMessage1Locked(earlyBuf, earlyLen);
                    QCAWpa2::wipe(earlyBuf, sizeof(earlyBuf));
                } else {
                    appendJoinTrace("ec");
                    fPci->setDiagStr("QCAJoinFirmwareStation", "echo-confirmed-awaiting-eapol");
                    setJoinStage(JoinStage::AwaitEapolM1, "awaiting-eapol-m1", 5000);
                }
            } else {
                appendJoinTrace("ok");
                fPci->setDiagStr("QCAJoinFirmwareStation", "connected");
                fPci->setDiagStr("QCAJoinOutcome", "connected");
                if (fJoin.handshakeAttempt) {
                    fPci->setDiagStr("QCAJoinHandshakeOutcome", "connected");
                }
                fPci->setDiagProp("QCAJoinResult", 0);
                fJoinNotify.connectedPending = true;
                fJoinNotify.channel = fJoin.channel;
                fJoinNotify.ssidLength = fJoin.ssidLength;
                fJoinNotify.linkRateMbps = fJoin.linkRateMbps;
                fJoinNotify.isHt = fJoin.isHt;
                fJoinNotify.isVht = fJoin.isVht;
                fJoinNotify.maxMcs = fJoin.maxMcs;
                fJoinNotify.bwMHz = fJoin.bwMHz;
                memcpy(fJoinNotify.bssid, fJoin.bssid, sizeof(fJoinNotify.bssid));
                memcpy(fJoinNotify.ssid, fJoin.ssid, sizeof(fJoinNotify.ssid));
                setJoinStage(JoinStage::Connected, "connected", 0);
            }
        }
        return;
    }

    if (fJoin.stage == JoinStage::ResettingVdev || fJoin.stage == JoinStage::DeletingVdev) {
        // The TLV firmware signals the sole outstanding delete with this event.
        if (eventId == WMI_EVENT_VDEV_DELETE_RESPONSE) fJoin.vdevDeleteConfirmed = true;
        if (eventId == WMI_ECHO_ID) {
            const u8 *echo = joinEventFields(event, length, TAG_STRUCT_ECHO_EVENT, sizeof(__le32));
            if (echo && readLE32(echo) == fJoinEchoCookie) fJoin.deleteEchoConfirmed = true;
        }
        return;
    }

    if (eventId == WMI_EVENT_VDEV_START_RESPONSE && fJoin.stage == JoinStage::Starting) {
        const u8 *start = joinEventFields(event, length, TAG_STRUCT_VDEV_START_RESPONSE, 16);
        if (!start || readLE32(start) != fJoin.vdevId || readLE32(start + 4) || readLE32(start + 8)) return;
        const u32 status = readLE32(start + 12);
        {
            QCAJoinDiag::Token<> t;
            t.str("sr").dec(status);
            appendJoinTrace(t.text);
        }
        fPci->setDiagProp("QCAJoinVdevStartStatus", status);
        if (status) {
            fPci->setDiagStr("QCAJoinOutcome", "vdev-start-rejected");
            finishStoppedStationJoin(kIOReturnIOError);
            return;
        }
        if (fJoin.abort) {
            cleanUpStationJoin(kIOReturnAborted, "cancelled");
            return;
        }
        if (setStaPsMode(fJoin.vdevId, WMI_STA_PS_MODE_DISABLED) != 0) {
            fPci->setDiagStr("QCAJoinPsSetup", "started-ps-disable-failed");
            cleanUpStationJoin(kIOReturnIOError, "ps-disable-send-failed");
            return;
        }
        fPci->setDiagStr("QCAJoinPsSetup", "started-ps-disabled");

        WmiPeerCreate command = {}; // Firmware generic peer on the active station VDEV.
        command.vdevId = cpu_to_le32(fJoin.vdevId);
        memcpy(command.mac.address, fJoin.bssid, sizeof(fJoin.bssid));
        u8 payload[sizeof(WmiTlvHeader) + sizeof(command)];
        u32 offset = 0;
        appendTlv(payload, &offset, TAG_STRUCT_PEER_CREATE, &command, sizeof(command));
        fJoin.peerCreateIssued = true;
        if (sendWmiCmd(WMI_PEER_CREATE_CMDID, payload, offset) != 0) {
            cleanUpStationJoin(kIOReturnIOError, "peer-create-send-failed");
            return;
        }
        setJoinStage(JoinStage::MappingPeer, "awaiting-peer-map");
        return;
    }

    if (eventId == WMI_EVENT_PEER_DELETE_RESPONSE && fJoin.stage == JoinStage::DeletingPeer) {
        const u8 *peer = joinEventFields(event, length, TAG_STRUCT_PEER_DELETE_RESPONSE, 12);
        fJoin.peerDeleteConfirmed = peer && readLE32(peer) == fJoin.vdevId &&
                                   memcmp(peer + 4, fJoin.bssid, sizeof(fJoin.bssid)) == 0;
        return;
    }

    if (eventId == WMI_EVENT_VDEV_STOPPED && fJoin.stage == JoinStage::Stopping) {
        const u8 *stop = joinEventFields(event, length, TAG_STRUCT_VDEV_STOPPED, 4);
        if (stop && readLE32(stop) == fJoin.vdevId)
            finishStoppedStationJoin(fJoin.result);
        return;
    }

    const bool association = fJoin.stage == JoinStage::Associating;
    if (eventId != WMI_EVENT_MGMT_RX || fJoin.abort) return;
    const u8 *frame = nullptr;
    u32 frameLength = 0, channel = 0, snr = 0;
    if (!readManagementEvent(event, length, frame, frameLength, channel, snr)) return;

    // Handle AP Deauthentication (0xc0) / Disassociation (0xa0) while associating or connected.
    if (fJoin.stage >= JoinStage::Associating && fJoin.stage <= JoinStage::Connected &&
        frameLength >= 26) {
        const u16 fc0 = frame[0];
        if ((fc0 & 0x0c) == 0 && ((fc0 & 0xfc) == 0xc0 || (fc0 & 0xfc) == 0xa0) &&
            memcmp(frame + 10, fJoin.bssid, 6) == 0 &&
            memcmp(frame + 16, fJoin.bssid, 6) == 0) {
            static constexpr u8 kBroadcast[6] = {0xff, 0xff, 0xff, 0xff, 0xff, 0xff};
            if (memcmp(frame + 4, fJoin.station, 6) == 0 ||
                memcmp(frame + 4, kBroadcast, 6) == 0) {
                const u16 reason = QCAStationManagement::read16(frame + 24);
                {
                    QCAJoinDiag::Token<> t;
                    t.str((fc0 & 0xfc) == 0xc0 ? "da" : "di").dec(reason);
                    appendJoinTrace(t.text);
                }
                fPci->setDiagProp("QCAJoinDisconnectReason", reason);
                fJoin.unexpectedDisconnect = true;
                fJoin.disconnectReason = reason;
                cleanUpStationJoin(kIOReturnOffline, (fc0 & 0xfc) == 0xc0 ? "ap-deauth" : "ap-disassoc");
                return;
            }
        }
    }

    if (!association && fJoin.stage != JoinStage::Authenticating) return;
    const u32 joinFreq = QCAScanChannels::channelToFrequency(fJoin.channel);
    if (channel && channel != fJoin.channel && channel != joinFreq) return;

    u16 status = 0, aid = 0;
    using QCAStationManagement::Reply;
    const Reply reply = QCAStationManagement::readReply(frame, frameLength, fJoin.station, fJoin.bssid,
                                                       association, status, aid);
    if (reply == Reply::None) return;
    {
        QCAJoinDiag::Token<> t;
        t.str(association ? "srx" : "ar").dec(status);
        appendJoinTrace(t.text);
    }
    fPci->setDiagProp(association ? "QCAJoinAssociationStatus" : "QCAJoinAuthenticationStatus", status);
    if (reply == Reply::Rejected) {
        cleanUpStationJoin(kIOReturnError, association ? "association-rejected" : "authentication-rejected");
    } else if (reply == Reply::Authenticated) {
        setJoinStage(JoinStage::SendAssociation, "authenticated");
    } else if (reply == Reply::Associated) {
        fJoin.handshakeAttempt = true;
        fHandshakeTrace.assign(fLastJoinTrace);
        fPci->setDiagStr("QCAJoinHandshakeTrace", fHandshakeTrace.text);
        fPci->setDiagStr("QCAJoinHandshakeOutcome", "in-progress");
        fPci->setDiagProp("QCAJoinAID", aid);
        fPci->setDiagProp("QCAJoinLastAcceptedAID", aid);
        fPci->setDiagProp("QCAJoinAssociationAcceptedCount", ++fJoinAcceptedCount);
        // The success reply has a 24-byte header and six fixed bytes.
        const bool fiveGHz = QCAScanChannels::is5GHzChannel(fJoin.channel);
        if (!QCAStationManagement::selectLegacyRates(frame + 30, frameLength - 30, fJoin.legacyRates, fiveGHz)) {
            cleanUpStationJoin(kIOReturnUnsupported, "no-compatible-legacy-rates");
            return;
        }
        fJoin.assocApCaps = {};
        if (!QCAStationManagement::extractHtWmmCaps(frame + 30, frameLength - 30, fJoin.assocApCaps)) {
            cleanUpStationJoin(kIOReturnInvalid, "malformed-assoc-ies");
            return;
        }
        fPci->setDiagProp("QCAJoinAssocHasHt", fJoin.assocApCaps.hasHt ? 1U : 0U);
        fPci->setDiagProp("QCAJoinAssocHasVht", fJoin.assocApCaps.hasVht ? 1U : 0U);
        fPci->setDiagProp("QCAJoinAssocHasWmm", fJoin.assocApCaps.hasWmm ? 1U : 0U);
        fJoin.aid = aid;
        fJoin.apCapabilities = QCAStationManagement::read16(frame + 24);
        fJoinNotify.associatedPending = true;
        memcpy(fJoinNotify.bssid, fJoin.bssid, sizeof(fJoinNotify.bssid));
        fJoinNotify.assocRsnLength = fJoin.wpa2 ? fJoin.rsn.apIELength : 0;
        if (fJoinNotify.assocRsnLength) {
            memcpy(fJoinNotify.assocRsn, fJoin.rsn.apIE, fJoinNotify.assocRsnLength);
        }
        setJoinStage(JoinStage::ConfigureFirmware, "configuring-firmware-station");
    }
}

void QCAWMI::finishStoppedStationJoin(IOReturn status)
{
    if (fJoin.vdevId == 0) {
        fPci->setDiagStr("QCAJoinCleanup", "hardware-vdev-idle");
        finishStationJoin(fJoin.abort ? kIOReturnAborted : status, false);
        return;
    }

    // The scan VDEV retains its factory address. Wait for this private VDEV
    // to be removed before returning to discovery or reusing its ID.
    fJoin.result = status;
    if (deleteVdev(fJoin.vdevId) != 0 || sendWmiEcho(++fJoinEchoCookie) != 0) {
        fPci->setDiagStr("QCAJoinCleanup", "private-vdev-delete-send-failed");
        finishStationJoin(kIOReturnIOError, true);
        return;
    }
    setJoinStage(JoinStage::DeletingVdev, "awaiting-private-vdev-delete");
}

void QCAWMI::serviceStationJoin()
{
    const auto stage = fJoin.stage;
    if (stage == JoinStage::Idle || stage == JoinStage::ResetRequired || stage == JoinStage::Connected) return;
    uint64_t now;
    clock_get_uptime(&now);
    const bool timedOut = now >= fJoin.deadline;
    auto *htt = fPci->getHTT();

    if (stage == JoinStage::WaitingForScan) {
        if (fJoin.abort || timedOut) {
            const char *outcome = fJoin.abort ? "cancelled" : "scan-drain-timeout";
            appendJoinTrace(fJoin.abort ? "end(cancelled)" : "end(scan-tmo)");
            fPci->setDiagStr("QCAJoinOutcome", outcome);
            finishStationJoin(fJoin.abort ? kIOReturnAborted : kIOReturnTimeout, false);
        } else if (!fScanId && fScanStateUnconfirmed) {
            appendJoinTrace("end(scan-unconf)");
            fPci->setDiagStr("QCAJoinOutcome", "scan-completion-unconfirmed");
            finishStationJoin(kIOReturnNotReady, false);
        } else if (!fScanId && !htt->managementTransmitPending()) {
            fPci->setDiagStr("QCAJoinCleanup", "pending");
            if (fJoin.vdevId == 0 && !fJoin.hardwareVdevReset) {
                fJoin.vdevDeleteConfirmed = false;
                fJoin.deleteEchoConfirmed = false;
                fTxPause.clearVdev(0);
                if (deleteVdev(0) != 0 || sendWmiEcho(++fJoinEchoCookie) != 0) {
                    appendJoinTrace("rst-err");
                    fPci->setDiagStr("QCAJoinOutcome", "hardware-vdev-delete-send-failed");
                    finishStationJoin(kIOReturnIOError, true);
                } else {
                    fJoin.vdevDeletedPendingRecreate = true;
                    appendJoinTrace("rst");
                    setJoinStage(JoinStage::ResettingVdev, "resetting-hardware-vdev");
                }
                return;
            }
            if (fJoin.vdevId == kPrivateStationVdev) {
                fTxPause.clearVdev(fJoin.vdevId);
                if (createVdev(fJoin.vdevId, fJoin.station) != 0) {
                    appendJoinTrace("cr-err");
                    fPci->setDiagStr("QCAJoinOutcome", "private-vdev-create-send-failed");
                    finishStationJoin(kIOReturnIOError, true);
                    return;
                }
                appendJoinTrace("cr");
            }
            (void)startConfiguredVdevLocked();
        }
        return;
    }

    if (stage == JoinStage::ResettingVdev) {
        if (fJoin.deleteEchoConfirmed && (!fSynchronousDelete || fJoin.vdevDeleteConfirmed)) {
            if (createVdev(0, fJoin.station) != 0) {
                appendJoinTrace("cr-err");
                fPci->setDiagStr("QCAJoinOutcome", "hardware-vdev-recreate-failed");
                finishStationJoin(kIOReturnIOError, true);
                return;
            }
            fJoin.vdevDeletedPendingRecreate = false;
            fJoin.hardwareVdevReset = true;
            appendJoinTrace("cr");
            if (fJoin.abort) {
                appendJoinTrace("end(cancelled)");
                fPci->setDiagStr("QCAJoinOutcome", "cancelled");
                finishStationJoin(kIOReturnAborted, false);
                return;
            }
            (void)startConfiguredVdevLocked();
        } else if (timedOut) {
            appendJoinTrace("rst-tmo");
            fPci->setDiagStr("QCAJoinOutcome", "hardware-vdev-reset-timeout");
            finishStationJoin(kIOReturnTimeout, true);
        }
        return;
    }

    if (stage == JoinStage::Starting) {
        if (timedOut) {
            fPci->setDiagStr("QCAJoinOutcome", "vdev-start-timeout");
            finishStationJoin(kIOReturnTimeout, true);
        }
        return;
    }
    if (stage == JoinStage::Cleanup) {
        if (htt->managementTransmitPending()) {
            if (timedOut) {
                fPci->setDiagStr("QCAJoinCleanup", "management-tx-drain-timeout");
                finishStationJoin(kIOReturnTimeout, true);
            }
            return;
        }
        if (fJoin.vdevUpAttempted) {
            if (sendVdevDown(fJoin.vdevId) != 0) {
                fPci->setDiagStr("QCAJoinCleanup", "vdev-down-send-failed");
                finishStationJoin(kIOReturnIOError, true);
                return;
            }
            fJoin.vdevUpAttempted = false;
        }
        if (fJoin.peerCreateIssued) {
            struct __attribute__((packed)) {
                __le32 vdev;
                WmiMacAddress mac;
            } command = {cpu_to_le32(fJoin.vdevId), {}};
            memcpy(command.mac.address, fJoin.bssid, sizeof(fJoin.bssid));
            u8 payload[sizeof(WmiTlvHeader) + sizeof(command)];
            u32 offset = 0;
            appendTlv(payload, &offset, TAG_STRUCT_PEER_DELETE, &command, sizeof(command));
            if (sendWmiCmd(WMI_PEER_DELETE_CMDID, payload, offset) != 0) {
                fPci->setDiagStr("QCAJoinCleanup", "peer-delete-send-failed");
                finishStationJoin(kIOReturnIOError, true);
                return;
            }
            setJoinStage(JoinStage::DeletingPeer, "awaiting-peer-delete");
            return;
        }
    }
    if (stage == JoinStage::DeletingPeer) {
        if (fJoin.peerCount || (fSynchronousDelete && !fJoin.peerDeleteConfirmed)) {
            if (timedOut) {
                fPci->setDiagStr("QCAJoinCleanup", "peer-delete-timeout");
                finishStationJoin(kIOReturnTimeout, true);
            }
            return;
        }
    }
    if (stage == JoinStage::Cleanup || stage == JoinStage::DeletingPeer) {
        if (stopVdev(fJoin.vdevId) != 0) {
            fPci->setDiagStr("QCAJoinCleanup", "vdev-stop-send-failed");
            finishStationJoin(kIOReturnIOError, true);
        } else {
            setJoinStage(JoinStage::Stopping, "awaiting-vdev-stop");
        }
        return;
    }
    if (stage == JoinStage::Stopping) {
        if (timedOut) {
            fPci->setDiagStr("QCAJoinCleanup", "vdev-stop-timeout");
            finishStationJoin(kIOReturnTimeout, true);
        }
        return;
    }

    if (stage == JoinStage::DeletingVdev) {
        if (fJoin.deleteEchoConfirmed && (!fSynchronousDelete || fJoin.vdevDeleteConfirmed)) {
            fTxPause.clearVdev(fJoin.vdevId);
            fPci->setDiagStr("QCAJoinCleanup", "private-vdev-removed");
            finishStationJoin(fJoin.abort ? kIOReturnAborted : fJoin.result, false);
        } else if (timedOut) {
            fPci->setDiagStr("QCAJoinCleanup", "private-vdev-delete-timeout");
            finishStationJoin(kIOReturnTimeout, true);
        }
        return;
    }

    if (fJoin.abort) {
        cleanUpStationJoin(kIOReturnAborted, "cancelled");
        return;
    }
    if (fJoin.pendingEapolWaitingPause && !fTxPause.isPaused(fJoin.vdevId) &&
        (stage == JoinStage::AwaitEapolM3 || fJoin.postM3.active)) {
        const bool isM4 = fJoin.pendingEapolIsM4;
        if (!sendHandshakeEapolNowLocked(fJoin.pendingEapol, fJoin.pendingEapolLength, isM4,
                                         isM4 ? "m4s#" : "m2s#")) {
            cleanUpStationJoin(kIOReturnIOError, isM4 ? "eapol-m4-tx-failed" : "eapol-m2-tx-failed");
            return;
        }
    }
    if (stage == JoinStage::ConfigureFirmware) {
        if (timedOut) cleanUpStationJoin(kIOReturnTimeout, "association-tx-drain-timeout");
        else if (!htt->managementTransmitPending() && !configureStationFirmware())
            cleanUpStationJoin(kIOReturnIOError, "firmware-station-setup-failed");
    } else if (stage == JoinStage::AwaitStationEcho) {
        if (timedOut) cleanUpStationJoin(kIOReturnTimeout, "firmware-station-echo-timeout");
    } else if (stage == JoinStage::AwaitEapolM1) {
        if (timedOut) cleanUpStationJoin(kIOReturnTimeout, "eapol-m1-timeout");
    } else if (stage == JoinStage::AwaitEapolM3) {
        if (timedOut) {
            cleanUpStationJoin(kIOReturnTimeout, "eapol-m3-timeout");
        } else if (!fJoin.pendingEapolWaitingPause && !fTxPause.isPaused(fJoin.vdevId) &&
                   fJoin.m2RetryDue && now >= fJoin.m2RetryAt && fJoin.lastM2Length) {
            fJoin.m2RetryDue = false;
            ++fJoin.m2RetryCount;
            if (!sendHandshakeEapolNowLocked(fJoin.lastM2, fJoin.lastM2Length, false, "m2r#")) {
                cleanUpStationJoin(kIOReturnIOError, "eapol-m2-tx-failed");
            }
        }
    } else if (stage == JoinStage::AwaitEapolM4Tx) {
        if (timedOut) cleanUpStationJoin(kIOReturnTimeout, "eapol-m4-tx-timeout");
    } else if (stage == JoinStage::AwaitPairwiseSecInd) {
        if (timedOut) cleanUpStationJoin(kIOReturnTimeout, "ptk-sec-ind-timeout");
    } else if (stage == JoinStage::AwaitGroupSecInd) {
        if (timedOut) cleanUpStationJoin(kIOReturnTimeout, "gtk-sec-ind-timeout");
    } else if (stage == JoinStage::AwaitConnectEcho) {
        if (timedOut) cleanUpStationJoin(kIOReturnTimeout, "port-authorize-echo-timeout");
    } else if (timedOut) {
        const char *outcome = stage == JoinStage::MappingPeer ? "peer-map-timeout" :
            stage == JoinStage::Authenticating ? "authentication-reply-timeout" :
            stage == JoinStage::SendAssociation ? "authentication-tx-drain-timeout" :
            "association-reply-timeout";
        cleanUpStationJoin(kIOReturnTimeout, outcome);
    } else if (fJoin.peerCount && (stage == JoinStage::MappingPeer || stage == JoinStage::SendAssociation) &&
               !htt->managementTransmitPending() && !fTxPause.isPaused(fJoin.vdevId)) {
        transmitJoinFrame(stage == JoinStage::SendAssociation);
    } else if ((stage == JoinStage::Authenticating || stage == JoinStage::Associating) &&
               fJoin.peerCount &&
               fJoin.mgmtRetry.shouldRetry(now, htt->managementTransmitPending(), fTxPause.isPaused(fJoin.vdevId))) {
        transmitJoinFrame(stage == JoinStage::Associating, true);
    }
}
#endif

int QCAWMI::createPeer(u32 vdevId, const u8 *peerMac)
{
    if (!peerMac) return -1;
    qca_info("WMI: creating peer %02x:%02x:%02x:%02x:%02x:%02x for VDEV %u",
             peerMac[0], peerMac[1], peerMac[2], peerMac[3], peerMac[4], peerMac[5], vdevId);
    WmiPeerCreate cmd = {};
    cmd.vdevId = cpu_to_le32(vdevId);
    memcpy(cmd.mac.address, peerMac, 6);
    cmd.type = cpu_to_le32(1); /* BSS peer */
    u8 tlv[sizeof(WmiTlvHeader) + sizeof(cmd)];
    u32 offset = 0;
    appendTlv(tlv, &offset, TAG_STRUCT_PEER_CREATE, &cmd, sizeof(cmd));
    return sendWmiCmd(WMI_PEER_CREATE_CMDID, tlv, offset);
}

int QCAWMI::associatePeer(u32 vdevId, const u8 *peerMac, apple80211_assoc_data *assoc)
{
    if (!peerMac || !assoc) return -1;
    qca_info("WMI: associating peer for VDEV %u", vdevId);
    WmiPeerAssoc cmd = {};
    memcpy(cmd.mac.address, peerMac, 6);
    cmd.vdevId = cpu_to_le32(vdevId);
    cmd.newAssociation = cpu_to_le32(1);
    cmd.associationId = cpu_to_le32(1);
    cmd.listenInterval = cpu_to_le32(10);
    cmd.nss = cpu_to_le32(1);
    WmiVhtRates vht = {};
    u8 payload[sizeof(WmiTlvHeader) * 4 + sizeof(cmd) + sizeof(vht)] = {};
    u32 offset = 0;
    appendTlv(payload, &offset, TAG_STRUCT_PEER_ASSOC, &cmd, sizeof(cmd));
    appendTlv(payload, &offset, TAG_ARRAY_BYTE, nullptr, 0); /* no legacy rates advertised */
    appendTlv(payload, &offset, TAG_ARRAY_BYTE, nullptr, 0); /* no HT rates advertised */
    appendTlv(payload, &offset, TAG_STRUCT_VHT_RATE_SET, &vht, sizeof(vht));
    if (sendWmiCmd(WMI_PEER_ASSOC_CMDID, payload, offset) != 0) return -1;
    WmiVdevUp up = {};
    up.id = cpu_to_le32(vdevId);
    up.associationId = cpu_to_le32(1);
    memcpy(up.bssid.address, peerMac, 6);
    u8 upTlv[sizeof(WmiTlvHeader) + sizeof(up)];
    u32 upOffset = 0;
    appendTlv(upTlv, &upOffset, TAG_STRUCT_VDEV_UP, &up, sizeof(up));
    return sendWmiCmd(WMI_VDEV_UP_CMDID, upTlv, upOffset);
}

int QCAWMI::installKey(u32 vdevId, apple80211_key *key)
{
    if (!key || !key->key_len || key->key_len > 32) return -1;
    qca_info("WMI: installing key index %u, len %u into hardware AES engine", key->key_index, key->key_len);
    u32 cipher;
    switch (key->key_cipher_type) {
        case APPLE80211_CIPHER_WEP_40:
        case APPLE80211_CIPHER_WEP_104: cipher = 1; break;
        case APPLE80211_CIPHER_TKIP: cipher = 2; break;
        case APPLE80211_CIPHER_AES_CCM: cipher = 4; break;
        case APPLE80211_CIPHER_AES_GCM: cipher = 9; break;
        default: qca_err("Unsupported Apple80211 cipher %u", key->key_cipher_type); return -1;
    }
    WmiInstallKey cmd = {};
    cmd.vdevId = cpu_to_le32(vdevId);
    memcpy(cmd.peer.address, key->key_ea.octet, 6);
    cmd.index = cpu_to_le32(key->key_index);
    cmd.flags = cpu_to_le32((key->key_ea.octet[0] & 1) ? 1 : 0);
    cmd.cipher = cpu_to_le32(cipher);
    cmd.keyLength = cpu_to_le32(key->key_len);
    if (key->key_rsc_len) {
        u64 rsc = 0;
        u32 rscLen = key->key_rsc_len < 8 ? key->key_rsc_len : 8;
        for (u32 i = 0; i < rscLen; ++i) rsc |= (u64)key->key_rsc[i] << (i * 8);
        cmd.rsc.low = cpu_to_le32((u32)rsc);
        cmd.rsc.high = cpu_to_le32((u32)(rsc >> 32));
    }
    u32 paddedKeyLength = (key->key_len + 3) & ~3U;
    u8 payload[sizeof(WmiTlvHeader) * 2 + sizeof(cmd) + 32] = {};
    u32 offset = 0;
    appendTlv(payload, &offset, TAG_STRUCT_INSTALL_KEY, &cmd, sizeof(cmd));
    WmiTlvHeader keyTlv;
    keyTlv.len = cpu_to_le16((u16)paddedKeyLength);
    keyTlv.tag = cpu_to_le16(TAG_ARRAY_BYTE);
    memcpy(payload + offset, &keyTlv, sizeof(keyTlv));
    offset += sizeof(keyTlv);
    memcpy(payload + offset, key->key, key->key_len);
    offset += paddedKeyLength;
    return sendWmiCmd(WMI_VDEV_INSTALL_KEY_CMDID, payload, offset);
}
