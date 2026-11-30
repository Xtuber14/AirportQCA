//
// QCAHTT.cpp - QCA9377 HTT 3.x 32-bit transmit/receive plumbing.
//
#include "QCAHTT.hpp"
#include "QCAPCIDevice.hpp"
#include "QCACopyEngine.hpp"
#include "QCAHTC.hpp"
#include <IOKit/network/IOOutputQueue.h>

static const u8 HTT_H2T_TX_FRAME = 1;
static const u8 HTT_H2T_AGGR_CFG = 5;
static const u8 HTT_T2H_RX_IND = 0x01;
static const u8 HTT_T2H_TX_COMPLETE = 7;
static const u8 HTT_T2H_RX_FRAG_IND = 0x0a;
static const u8 HTT_T2H_TX_INSPECT_IND = 0x0d;
static const u8 HTT_T2H_TX_CREDIT_UPDATE_IND = 0x0f;
static const u8 HTT_T2H_RX_OFFLOAD_DELIVER_IND = 0x11;
static const u32 HTT_TX_TYPE_ETHERNET = 2;
static const u32 HTT_TX_EXT_TID_DEFAULT = 0;
static const u32 HTT_TX_EXT_TID_NON_QOS = 16;
static const u32 HTT_TX_PEER_INVALID = 0xFFFF;
/* Match upstream ath10k_htt_init (36 + 4 + 8 + 2 = 50 -> 52 aligned). */
static const u32 HTT_TX_PREFETCH_BYTES = 50;
static const u32 HTT_MIN_ETHERNET_BYTES = 60;
static const u32 HTT_DESC_MAC_HEADER_PRESENT = 1U << 0;
static const u32 HTT_DESC_NO_AGGR = 1U << 1;
static const u32 HTT_DESC_NO_ENCRYPT = 1U << 2;
static const u16 HTT_RX_RING_FLAGS = 0xFFFF;
static const size_t HTT_RX_MESSAGE_CAPACITY = 2048;

static IOBufferMemoryDescriptor *allocatePreparedDMA(size_t length)
{
    IOBufferMemoryDescriptor *memory = IOBufferMemoryDescriptor::inTaskWithPhysicalMask(
        kernel_task, kIODirectionInOut | kIOMemoryHostPhysicallyContiguous,
        length, 0x00000000FFFFFFFFULL);
    if (!memory) return nullptr;
    if (memory->prepare() != kIOReturnSuccess) {
        memory->release();
        return nullptr;
    }
    return memory;
}

struct __attribute__((packed)) htt_rx_desc_offsets32 {
    __le16 mac80211Header;
    __le16 msduPayload;
    __le16 ppduStart;
    __le16 ppduEnd;
    __le16 mpduStart;
    __le16 mpduEnd;
    __le16 msduStart;
    __le16 msduEnd;
    __le16 attention;
    __le16 fragInfo;
};
struct __attribute__((packed)) htt_rx_ring32 {
    __le32 fwIndexAddress;
    __le32 ringAddress;
    __le16 ringLength;
    __le16 bufferSize;
    __le16 flags;
    __le16 initialIndex;
    htt_rx_desc_offsets32 offsets;
};
struct __attribute__((packed)) htt_rx_ring_setup32 {
    u8 ringCount;
    __le16 reserved;
    htt_rx_ring32 ring;
};
struct __attribute__((packed)) htt_rx_ring_command32 {
    u8 messageType;
    htt_rx_ring_setup32 setup;
};
static_assert(sizeof(htt_tx_buffer) == 40, "ath10k QCA9377 HTT TX buffer ABI mismatch");
static_assert(sizeof(htt_rx_ring32) == 36, "ath10k QCA9377 HTT RX ring ABI mismatch");
static_assert(sizeof(htt_rx_ring_command32) == 40, "ath10k QCA9377 HTT RX setup ABI mismatch");

QCAHTT::QCAHTT(QCAPCIDevice *pci)
    : fPci(pci), fEndpoint(ATH10K_HTC_EP_2), fNextMsduId(0), fLock(IOLockAlloc()),
      fRxRingMemory(nullptr), fRxBufferMemory(nullptr), fRxIndexMemory(nullptr),
      fRxBufferAddress(0), fRxFillIndex(0), fRxIndicationCount(0), fRxInOrderBuffers(0), fRxInOrderInvalid(0),
      fRxScratch(static_cast<u8 *>(IOMalloc(HTT_RX_MESSAGE_CAPACITY)))
{
    memset(fSlotInUse, 0, sizeof(fSlotInUse));
    memset(fTxPool, 0, sizeof(fTxPool));
    memset(fPending, 0, sizeof(fPending));
#if QCA_NATIVE_JOIN_TEST
    fSplitAmsdu = static_cast<SplitAmsduSlot *>(IOMalloc(sizeof(SplitAmsduSlot) * kMaxAmsduSubframes));
    if (fSplitAmsdu) memset(fSplitAmsdu, 0, sizeof(SplitAmsduSlot) * kMaxAmsduSubframes);
#endif
}

QCAHTT::~QCAHTT()
{
    if (fLock) IOLockLock(fLock);
#if QCA_NATIVE_JOIN_TEST
    if (fManagementDMA) {
        fManagementDMA->complete();
        fManagementDMA->release();
        fManagementDMA = nullptr;
    }
    if (fSplitAmsdu) {
        IOFree(fSplitAmsdu, sizeof(SplitAmsduSlot) * kMaxAmsduSubframes);
        fSplitAmsdu = nullptr;
    }
#endif
    for (u32 i = 0; i < 256; ++i) {
        if (fPending[i] && fPending[i] != fTxPool[i]) {
            fPending[i]->complete();
            fPending[i]->release();
        }
        fPending[i] = nullptr;
        fSlotInUse[i] = false;
        if (fTxPool[i]) {
            fTxPool[i]->complete();
            fTxPool[i]->release();
            fTxPool[i] = nullptr;
        }
    }
    if (fLock) {
        IOLockUnlock(fLock);
        IOLockFree(fLock);
        fLock = nullptr;
    }
    if (fRxScratch) { IOFree(fRxScratch, HTT_RX_MESSAGE_CAPACITY); fRxScratch = nullptr; }
    if (fRxRingMemory) { fRxRingMemory->complete(); fRxRingMemory->release(); fRxRingMemory = nullptr; }
    if (fRxBufferMemory) { fRxBufferMemory->complete(); fRxBufferMemory->release(); fRxBufferMemory = nullptr; }
    if (fRxIndexMemory) { fRxIndexMemory->complete(); fRxIndexMemory->release(); fRxIndexMemory = nullptr; }
}

bool QCAHTT::init()
{
    if (!fLock || !fRxScratch) return false;
    QCACopyEngine *ce = fPci->getCopyEngine();
    QCAHTC *htc = fPci->getHTC();
    if (!ce || !htc) return false;

    /* Negotiate the HTT ABI before submitting setup commands. */
    const u8 versionRequest[4] = { 0, 0, 0, 0 };
    if (htc->send(fEndpoint, (void *)versionRequest, sizeof(versionRequest)) != 0) {
        qca_err("Unable to send HTT version request");
        return false;
    }
    bool versionReceived = false;
    u8 response[64];
    for (u32 retry = 0; retry < 3000 && !versionReceived; ++retry) {
        u32 length = sizeof(response);
        /* The HTT data endpoint uses CE1 on the QCA6174 family and
           shares it with the HTC control endpoint, so the frame is
           taken through the HTC layer, which demultiplexes it. The
           payload is the HTT response header: msg type, minor, major
           (struct htt_ver_resp). */
        if (htc->recv(fEndpoint, response, &length) == 0) {
            if (length < 4) continue;
            if (response[0] != 0) continue;
            const u8 major = response[2];
            if (major != 2 && major != 3) {
                qca_err("Unsupported HTT target version %u.%u", major, response[1]);
                return false;
            }
            versionReceived = true;
            fPci->setDiagProp("QCAHttVer", ((u32)major << 8) | response[1]);
            qca_info("HTT target protocol version %u.%u", major, response[1]);
        } else {
            qca_mdelay(1);
        }
    }
    if (!versionReceived) {
        qca_err("Timed out waiting for HTT version response");
        return false;
    }

    const size_t ringBytes = QCAHTTRx::kRingSize * sizeof(__le32);
    const size_t bufferBytes = QCAHTTRx::kPoolSize;
    fRxRingMemory = allocatePreparedDMA(ringBytes);
    fRxBufferMemory = allocatePreparedDMA(bufferBytes);
    fRxIndexMemory = allocatePreparedDMA(sizeof(__le32));
    if (!fRxRingMemory || !fRxBufferMemory || !fRxIndexMemory) {
        qca_err("Unable to allocate/prepare 32-bit HTT RX DMA memory");
        return false;
    }
    IOByteCount ringSegment = 0, bufferSegment = 0, indexSegment = 0;
    const u64 ringPaddr = fRxRingMemory->getPhysicalSegment(0, &ringSegment);
    const u64 buffersPaddr = fRxBufferMemory->getPhysicalSegment(0, &bufferSegment);
    const u64 indexPaddr = fRxIndexMemory->getPhysicalSegment(0, &indexSegment);
    if (!fRxRingMemory->getBytesNoCopy() || !fRxBufferMemory->getBytesNoCopy() ||
        !fRxIndexMemory->getBytesNoCopy() || !ringPaddr || !buffersPaddr || !indexPaddr ||
        ringSegment < ringBytes || bufferSegment < bufferBytes || indexSegment < sizeof(__le32) ||
        ringPaddr + ringBytes > 0x100000000ULL ||
        buffersPaddr + bufferBytes > 0x100000000ULL || indexPaddr + sizeof(__le32) > 0x100000000ULL) {
        qca_err("HTT RX DMA allocation is outside the QCA9377 32-bit address window");
        return false;
    }
    fRxBufferAddress = buffersPaddr;
    memset(fRxRingMemory->getBytesNoCopy(), 0, ringBytes);
    if (!postRxBuffers(QCAHTTRx::kFillLevel)) return false;

    htt_rx_ring_command32 command = {};
    command.messageType = 2; /* HTT_H2T_MSG_TYPE_RX_RING_CFG */
    command.setup.ringCount = 1;
    command.setup.ring.fwIndexAddress = cpu_to_le32((u32)indexPaddr);
    command.setup.ring.ringAddress = cpu_to_le32((u32)ringPaddr);
    command.setup.ring.ringLength = cpu_to_le16(QCAHTTRx::kRingSize);
    command.setup.ring.bufferSize = cpu_to_le16(QCAHTTRx::kBufferSize);
    command.setup.ring.flags = cpu_to_le16(HTT_RX_RING_FLAGS);
    command.setup.ring.initialIndex = cpu_to_le16((u16)fRxFillIndex);
    /* QCA988x/QCA9377 htt_rx_desc_v1 offsets from ath10k rx_desc.h. */
    command.setup.ring.offsets.mac80211Header = cpu_to_le16(59);
    command.setup.ring.offsets.msduPayload = cpu_to_le16(75);
    command.setup.ring.offsets.ppduStart = cpu_to_le16(21);
    command.setup.ring.offsets.ppduEnd = cpu_to_le16(31);
    command.setup.ring.offsets.mpduStart = cpu_to_le16(3);
    command.setup.ring.offsets.mpduEnd = cpu_to_le16(20);
    command.setup.ring.offsets.msduStart = cpu_to_le16(6);
    command.setup.ring.offsets.msduEnd = cpu_to_le16(10);
    command.setup.ring.offsets.attention = cpu_to_le16(1);
    command.setup.ring.offsets.fragInfo = cpu_to_le16(2);
    OSSynchronizeIO();
    if (htc->send(fEndpoint, &command, sizeof(command)) != 0) {
        qca_err("Unable to configure QCA9377 HTT RX ring");
        return false;
    }
    /* Match ath10k_htt_setup default aggregation limits (ampdu=64, amsdu=3). */
    const u8 aggrCfg[3] = { HTT_H2T_AGGR_CFG, 64, 3 };
    if (htc->send(fEndpoint, (void *)aggrCfg, sizeof(aggrCfg)) != 0) {
        qca_err("Unable to configure QCA9377 HTT aggregation limits");
        return false;
    }
    qca_info("Configured QCA9377 HTT RX ring: %u entries, %u initially posted",
             (u32)QCAHTTRx::kRingSize, (u32)QCAHTTRx::kFillLevel);
    fPci->setDiagProp("QCAHttRxIndications", fRxIndicationCount);
    fPci->setDiagProp("QCAHttRxInOrderBuffers", fRxInOrderBuffers);
    fPci->setDiagProp("QCAHttRxInOrderInvalid", fRxInOrderInvalid);
    return true;
}

bool QCAHTT::postRxBuffers(uint16_t count)
{
    if (!fRxPool.canPost(count)) return false;
    auto *ring = static_cast<volatile __le32 *>(fRxRingMemory->getBytesNoCopy());
    auto *buffers = static_cast<u8 *>(fRxBufferMemory->getBytesNoCopy());
    auto *index = static_cast<volatile __le32 *>(fRxIndexMemory->getBytesNoCopy());
    for (uint16_t i = 0; i < count; ++i) {
        uint16_t slot = 0;
        if (!fRxPool.postNext(slot)) return false;
        const size_t offset = slot * QCAHTTRx::kBufferSize;
        // Clear the descriptor's attention word before passing it to firmware.
        memset(buffers + offset + QCAHTTRx::kAttentionOffset, 0, sizeof(__le32));
        ring[fRxFillIndex] = cpu_to_le32(static_cast<u32>(fRxBufferAddress + offset));
        fRxFillIndex = QCAHTTRx::nextIndex(fRxFillIndex);
    }
    OSSynchronizeIO();
    *index = cpu_to_le32(fRxFillIndex);
    return true;
}

bool QCAHTT::recycleRxIndication(const u8 *message, size_t length, uint16_t &count)
{
    uint16_t slots[HTT_RX_MESSAGE_CAPACITY / QCAHTTRx::kInOrderEntrySize];
    if (!QCAHTTRx::claimInOrderBuffers(message, length, fRxBufferAddress, fRxPool,
        slots, sizeof(slots) / sizeof(slots[0]), count)) return false;

    const auto *buffers = static_cast<const u8 *>(fRxBufferMemory->getBytesNoCopy());
    OSSynchronizeIO();
    // Offloaded frames have a different DMA header. Other frames must have
    // the MSDU completion bit set before software reclaims their storage.
    if (!(message[1] & QCAHTTRx::kOffloadFlag)) {
        for (uint16_t i = 0; i < count; ++i) {
            if (QCAHTTRx::descriptorComplete(buffers + slots[i] * QCAHTTRx::kBufferSize)) continue;
            while (count) fRxPool.restore(slots[--count]);
            return false;
        }
    }
#if QCA_NATIVE_JOIN_TEST
    QCAHTTRx::Payload localChain[kMaxAmsduSubframes];
    u8 localCount = 0;
    bool inChain = (fSplitAmsduCount > 0);
    u16 chainPeer = fSplitChainPeer;
    u8 chainVdev = fSplitChainVdev;
    bool chainEncrypted = fSplitChainEncrypted;
    auto dropOpenChain = [&]() {
        if (inChain || fSplitAmsduCount || localCount) {
            ++fRxDropChain;
            fRxIndDiagDirty = true;
        }
        fSplitAmsduCount = 0;
        localCount = 0;
        inChain = false;
    };

    for (uint16_t i = 0; i < count; ++i) {
        const u8 *entry = message + QCAHTTRx::kInOrderHeaderSize + i * QCAHTTRx::kInOrderEntrySize;
        const u8 *buf = buffers + slots[i] * QCAHTTRx::kBufferSize;
        QCAHTTRx::Payload payload = {};
        QCAHTTRx::DropReason dropReason = QCAHTTRx::DropReason::None;
        u32 badWord = 0;
        if (!QCAHTTRx::inspectInOrderMsdu(message, entry, buf, payload, true, dropReason, badWord)) {
            switch (dropReason) {
                case QCAHTTRx::DropReason::FwDiscard: ++fRxDropFw; break;
                case QCAHTTRx::DropReason::Attention:
                    ++fRxDropAttn;
                    fRxLastBadAttn = badWord;
                    break;
                case QCAHTTRx::DropReason::FragInfo:
                    ++fRxDropFrag;
                    fRxLastFrag = badWord;
                    break;
                case QCAHTTRx::DropReason::Continuation: ++fRxDropChain; break;
                default:
                    ++fRxDropFmt;
                    fRxLastBadFmt = badWord;
                    break;
            }
            fRxIndDiagDirty = true;
            dropOpenChain();
            continue;
        }
        if (payload.isFirstMsdu && payload.isLastMsdu) {
            dropOpenChain();
            ++fRxInspectableCount;
            fPci->processStationData(payload);
            continue;
        }

        ++fRxAmsduSubframes;
        fRxIndDiagDirty = true;
        if (payload.isFirstMsdu) {
            dropOpenChain();
            inChain = true;
            chainPeer = payload.peer;
            chainVdev = payload.vdev;
            chainEncrypted = payload.encrypted;
        } else if (!inChain || payload.peer != chainPeer || payload.vdev != chainVdev) {
            dropOpenChain();
            ++fRxDropChain;
            continue;
        } else {
            payload.encrypted = chainEncrypted;
        }

        if (fSplitAmsduCount + localCount >= kMaxAmsduSubframes) {
            dropOpenChain();
            continue;
        }
        localChain[localCount++] = payload;
        if (payload.isLastMsdu) {
            for (u8 s = 0; s < fSplitAmsduCount; ++s) {
                const auto &sp = fSplitAmsdu[s];
                QCAHTTRx::Payload sub = {
                    sp.bytes, sp.length, sp.peer, sp.vdev, sp.format,
                    sp.encrypted, sp.isFirstMsdu, false
                };
                ++fRxInspectableCount;
                fPci->processStationData(sub);
            }
            for (u8 l = 0; l < localCount; ++l) {
                ++fRxInspectableCount;
                fPci->processStationData(localChain[l]);
            }
            fSplitAmsduCount = 0;
            localCount = 0;
            inChain = false;
        }
    }

    if (inChain && localCount > 0) {
        if (fSplitAmsdu && fSplitAmsduCount + localCount <= kMaxAmsduSubframes) {
            for (u8 l = 0; l < localCount; ++l) {
                auto &dst = fSplitAmsdu[fSplitAmsduCount++];
                memcpy(dst.bytes, localChain[l].bytes, localChain[l].length);
                dst.length = localChain[l].length;
                dst.peer = localChain[l].peer;
                dst.vdev = localChain[l].vdev;
                dst.format = localChain[l].format;
                dst.encrypted = localChain[l].encrypted;
                dst.isFirstMsdu = localChain[l].isFirstMsdu;
            }
            fSplitChainPeer = chainPeer;
            fSplitChainVdev = chainVdev;
            fSplitChainEncrypted = chainEncrypted;
        } else {
            dropOpenChain();
        }
    }
#endif
    return postRxBuffers(count);
}

int QCAHTT::transmitInternal(const uint8_t *bytes, mbuf_t m, u32 packetLength,
                             bool raw80211, bool noEncrypt, u8 vdevId, u16 *outMsduId)
{
    if (outMsduId) *outMsduId = HTT_TX_PEER_INVALID;
    if ((!bytes && !m) || !fLock || vdevId > 0x3f) return kIOReturnBadArgument;
    QCACopyEngine *ce = fPci->getCopyEngine();
    if (!ce) return kIOReturnNotReady;
    if (!packetLength || packetLength > 65535) return kIOReturnMessageTooLarge;

    /* The packet and fragment descriptor share a 32-bit contiguous DMA region.
     * Pad sub-60B Ethernet frames to IEEE 802.3 minimum wire size so fragments[0]
     * always extends past the 52-byte ath10k TX prefetch prefix. */
    const u32 wireLength = (!raw80211 && packetLength < HTT_MIN_ETHERNET_BYTES)
        ? HTT_MIN_ETHERNET_BYTES : packetLength;
    const u32 rawPrefetch = wireLength < HTT_TX_PREFETCH_BYTES ? wireLength : HTT_TX_PREFETCH_BYTES;
    const u32 prefetch = (rawPrefetch + 3U) & ~3U;
    const u32 paddedPacketLen = wireLength < prefetch ? prefetch : wireLength;
    const u32 dmaLength = (u32)sizeof(htt_tx_buffer) + paddedPacketLen;
    const bool usePool = dmaLength <= kTxPoolSlotSize;

    IOLockLock(fLock);
#if QCA_NATIVE_JOIN_TEST
    const bool qosEnabled = fStationQos;
#else
    const bool qosEnabled = false;
#endif
    u32 attempts = 0;
    u16 msduId = fNextMsduId;
    while (fSlotInUse[msduId] && attempts++ < 256) msduId = (u16)((msduId + 1) & 0xff);
    if (attempts >= 256) {
        IOLockUnlock(fLock);
        return kIOReturnNoResources;
    }
    fNextMsduId = (u16)((msduId + 1) & 0xff);
    fSlotInUse[msduId] = true;
    IOBufferMemoryDescriptor *dma = usePool ? fTxPool[msduId] : nullptr;
    IOLockUnlock(fLock);

    if (!dma) {
        const size_t allocLength = usePool ? kTxPoolSlotSize : dmaLength;
        dma = allocatePreparedDMA(allocLength);
        if (!dma) {
            IOLockLock(fLock);
            fSlotInUse[msduId] = false;
            IOLockUnlock(fLock);
            return kIOReturnNoMemory;
        }
    }

    auto *tx = (htt_tx_buffer *)dma->getBytesNoCopy();
    IOByteCount segment = 0;
    const u64 baseAddress = dma->getPhysicalSegment(0, &segment);
    if (!tx || !baseAddress || segment < dmaLength || baseAddress + dmaLength > 0x100000000ULL) {
        if (dma != fTxPool[msduId]) {
            dma->complete();
            dma->release();
        }
        IOLockLock(fLock);
        fSlotInUse[msduId] = false;
        IOLockUnlock(fLock);
        return kIOReturnNoResources;
    }
    memset(tx, 0, sizeof(*tx));
    if (m) {
        mbuf_copydata(m, 0, packetLength, tx->packet);
    } else {
        memcpy(tx->packet, bytes, packetLength);
    }
    if (paddedPacketLen > packetLength) {
        memset(tx->packet + packetLength, 0, paddedPacketLen - packetLength);
    }

    IOLockLock(fLock);
    if (usePool && !fTxPool[msduId]) fTxPool[msduId] = dma;
    fPending[msduId] = dma;
    IOLockUnlock(fLock);

    tx->fragments[0].address = cpu_to_le32((u32)(baseAddress + sizeof(*tx)));
    tx->fragments[0].length = cpu_to_le32(wireLength);
    tx->htc.eid = fEndpoint;
    tx->htc.flags = 0;
    tx->htc.len = cpu_to_le16((u16)(sizeof(tx->commandType) + sizeof(tx->descriptor) + prefetch));
    tx->commandType = HTT_H2T_TX_FRAME;
    const u8 txFlags0 = (u8)((((raw80211 ? 0 : HTT_TX_TYPE_ETHERNET) << 5)) |
        (raw80211 ? HTT_DESC_MAC_HEADER_PRESENT : 0) |
        (!raw80211 && noEncrypt ? HTT_DESC_NO_AGGR : 0) |
        (noEncrypt ? HTT_DESC_NO_ENCRYPT : 0));
    const bool multicast = !raw80211 && ((tx->packet[0] & 0x01U) != 0);
    const u32 extTid = (qosEnabled && !raw80211 && !noEncrypt && !multicast)
        ? HTT_TX_EXT_TID_DEFAULT : HTT_TX_EXT_TID_NON_QOS;
    // PCIe LL targets do not set SDIO/HL POSTPONED on fresh data MSDUs.
    const u16 txFlags1 = (u16)((vdevId & 0x3fU) | ((extTid & 0x1fU) << 6));
    tx->descriptor.flags0 = txFlags0;
    tx->descriptor.flags1 = cpu_to_le16(txFlags1);
    tx->descriptor.length = cpu_to_le16((u16)wireLength);
    tx->descriptor.msduId = cpu_to_le16(msduId);
    tx->descriptor.fragmentsAddress = cpu_to_le32((u32)baseAddress);
    tx->descriptor.peerId = cpu_to_le32(HTT_TX_PEER_INVALID);
    OSSynchronizeIO();
    if (outMsduId) *outMsduId = msduId;

    /* CE4 carries HTC + HTT metadata + a prefetched portion; the target reads
     * the complete MSDU through the 32-bit fragment descriptor. */
    const u32 ceLength = (u32)(sizeof(tx->htc) + sizeof(tx->commandType) + sizeof(tx->descriptor) + prefetch);
    bool submitted = false;
    int result = ce->send(4, &tx->htc, ceLength, &submitted, 0);
    if (result != 0) {
        if (!submitted) {
            IOLockLock(fLock);
            if (fPending[msduId] == dma) {
                fPending[msduId] = nullptr;
                fSlotInUse[msduId] = false;
            }
            IOBufferMemoryDescriptor *releaseDma = (dma != fTxPool[msduId]) ? dma : nullptr;
            IOLockUnlock(fLock);
            if (releaseDma) {
                releaseDma->complete();
                releaseDma->release();
            }
        }
        return kIOReturnOutputDropped;
    }

#if QCA_NATIVE_JOIN_TEST
    IOLockLock(fLock);
    ++fDataTxSubmitCount;
    if (extTid == HTT_TX_EXT_TID_DEFAULT) ++fQosTxCount;
    fLastTxSubmitMsdu = msduId;
    fLastTxLen = wireLength;
    fLastTxPrefetch = prefetch;
    fLastTxFlags0 = txFlags0;
    fLastTxFlags1 = txFlags1;
    fTxSubmitDiagDirty = true;
    IOLockUnlock(fLock);
#endif
    if (m) fPci->freePacket(m);
    return kIOReturnOutputSuccess;
}

int QCAHTT::transmit(mbuf_t m, bool raw80211, u8 vdevId)
{
    if (!m) return kIOReturnBadArgument;
    const u32 packetLength = (u32)mbuf_pkthdr_len(m);
    return transmitInternal(nullptr, m, packetLength, raw80211, false, vdevId, nullptr);
}

UInt32 QCAHTT::transmitPacket(mbuf_t m, u8 vdevId)
{
    return static_cast<UInt32>(transmit(m, false, vdevId));
}

int QCAHTT::transmitRaw80211(mbuf_t m)
{
    return transmit(m, true, 0);
}

#if QCA_NATIVE_JOIN_TEST
void QCAHTT::setStationQosEnabled(bool enabled)
{
    if (!fLock) return;
    IOLockLock(fLock);
    fStationQos = enabled;
    IOLockUnlock(fLock);
}

IOReturn QCAHTT::transmitEthernetFrame(const uint8_t *frame, u32 length, u8 vdevId,
                                       bool noEncrypt, u16 *outMsduId)
{
    if (!frame || length < 14 || length > 2048) return kIOReturnBadArgument;
    const int status = transmitInternal(frame, nullptr, length, false, noEncrypt, vdevId, outMsduId);
    return status == kIOReturnOutputSuccess ? kIOReturnSuccess : kIOReturnIOError;
}
#endif

void QCAHTT::completeMsdu(u16 msduId, u8 txStatus)
{
    if (msduId >= 256 || !fLock) return;
    IOLockLock(fLock);
    IOBufferMemoryDescriptor *pending = fPending[msduId];
    IOBufferMemoryDescriptor *releaseDma = (pending && pending != fTxPool[msduId]) ? pending : nullptr;
    fPending[msduId] = nullptr;
    fSlotInUse[msduId] = false;
#if QCA_NATIVE_JOIN_TEST
    ++fDataTxCompleteCount;
    fLastTxDoneMsdu = msduId;
    fLastTxDoneStatus = txStatus;
    fTxDoneDiagDirty = true;
#endif
    IOLockUnlock(fLock);
    if (releaseDma) {
        releaseDma->complete();
        releaseDma->release();
    }
#if QCA_NATIVE_JOIN_TEST
    fPci->notifyDataTxComplete(msduId, txStatus);
#else
    (void)txStatus;
#endif
}

#if QCA_NATIVE_JOIN_TEST
bool QCAHTT::managementTransmitPending()
{
    if (!fLock) return true;
    IOLockLock(fLock);
    const bool pending = fManagementDMA != nullptr;
    IOLockUnlock(fLock);
    return pending;
}

int QCAHTT::transmitStationManagement(const uint8_t *frame, uint32_t length, u8 vdevId)
{
    auto *ce = fPci->getCopyEngine();
    if (!ce || !fLock || !frame || length < 24 || length > 384 || vdevId > 0x3f ||
        (frame[0] != 0xb0 && frame[0] != 0))
        return kIOReturnBadArgument;

    IOLockLock(fLock);
    if (fManagementDMA) {
        IOLockUnlock(fLock);
        return kIOReturnBusy;
    }

    const u32 prefetch = ((length < 50 ? length : 50) + 3U) & ~3U;
    const size_t dmaLength = sizeof(htt_tx_buffer) + length + 4;
    auto *memory = allocatePreparedDMA(dmaLength);
    if (!memory) {
        IOLockUnlock(fLock);
        return kIOReturnNoMemory;
    }
    IOByteCount segment = 0;
    const u64 address = memory->getPhysicalSegment(0, &segment);
    auto *tx = static_cast<htt_tx_buffer *>(memory->getBytesNoCopy());
    if (!address || segment < dmaLength || address + dmaLength > 0x100000000ULL || !tx) {
        memory->complete();
        memory->release();
        IOLockUnlock(fLock);
        return kIOReturnNoResources;
    }
    bzero(tx, dmaLength);
    memcpy(tx->packet, frame, length);
    fManagementId = fManagementId < 1055 ? fManagementId + 1 : 256;
    tx->htc.eid = fEndpoint;
    tx->htc.control1 = fManagementSequence++;
    tx->htc.len = cpu_to_le16(static_cast<u16>(1 + sizeof(tx->descriptor) + prefetch));
    tx->commandType = HTT_H2T_TX_FRAME;
    // HTT v3 management frames use a direct packet address with no encryption; PCIe LL omits POSTPONED.
    tx->descriptor.flags0 = 0x65;
    tx->descriptor.flags1 = cpu_to_le16((17U << 6) | vdevId);
    tx->descriptor.length = cpu_to_le16(static_cast<u16>(length));
    tx->descriptor.msduId = cpu_to_le16(fManagementId);
    tx->descriptor.fragmentsAddress = cpu_to_le32(static_cast<u32>(address + sizeof(*tx)));
    tx->descriptor.peerId = cpu_to_le32(HTT_TX_PEER_INVALID);

    // Ownership is recorded before the CE doorbell. A post-doorbell timeout
    // still leaves a valid packet for a possible late firmware fetch.
    fManagementDMA = memory;
    bool submitted = false;
    const u32 commandLength = sizeof(tx->htc) + 1 + sizeof(tx->descriptor) + prefetch;
    const int result = ce->send(4, &tx->htc, commandLength, &submitted, static_cast<u16>(fEndpoint << 2));
    if (result != 0 && !submitted) {
        fManagementDMA = nullptr;
        memory->complete();
        memory->release();
    }
    IOLockUnlock(fLock);
    return result == 0 ? kIOReturnSuccess : kIOReturnIOError;
}

void QCAHTT::completeManagement(u32 id, u32 status)
{
    if (!fLock || id < 256 || id > 1055) return;
    IOLockLock(fLock);
    auto *memory = id == fManagementId ? fManagementDMA : nullptr;
    if (memory) fManagementDMA = nullptr;
    IOLockUnlock(fLock);
    if (!memory) return;
    memory->complete();
    memory->release();
    fPci->setDiagProp("QCAJoinManagementTxStatus", status);
    fPci->setDiagProp("QCAJoinManagementTxId", id);
    fPci->notifyManagementTxComplete(id, status);
}
#endif

void QCAHTT::receivePackets()
{
    QCAHTC *htc = fPci->getHTC();
    if (!htc || !fRxScratch) return;
    const u32 previousRxIndications = fRxIndicationCount;
    const u32 previousInOrderBuffers = fRxInOrderBuffers;
    const u32 previousInOrderInvalid = fRxInOrderInvalid;
#if QCA_NATIVE_JOIN_TEST
    const u32 previousRxInspectable = fRxInspectableCount;
    const u32 previousTxInspect = fTxInspectCount;
    const u32 previousTxCreditInd = fTxCreditIndCount;
    const u32 previousOtherT2h = fOtherT2hCount;
#endif
    for (u32 count = 0; count < 1024; ++count) {
        u32 payloadLength = HTT_RX_MESSAGE_CAPACITY;
        /* The frame is taken through the HTC layer: on the QCA6174
           family the HTT data endpoint shares CE1 with the HTC
           control endpoint. */
        if (htc->recv(fEndpoint, fRxScratch, &payloadLength) != 0) break;
        if (payloadLength == 0) continue;
        const u8 type = fRxScratch[0];
        if (type == QCAHTTRx::kInOrderAddressIndication) {
            ++fRxIndicationCount;
            uint16_t buffers = 0;
            if (recycleRxIndication(fRxScratch, payloadLength, buffers)) {
                fRxInOrderBuffers += buffers;
            } else {
                ++fRxInOrderInvalid;
            }
            continue;
        }
#if QCA_NATIVE_JOIN_TEST
        if (type == 0x03 || type == 0x04) {
            fPci->processStationPeerEvent(fRxScratch, payloadLength);
            continue;
        }
        if (type == 0x0b) {
            fPci->processStationSecurityIndication(fRxScratch, payloadLength);
            continue;
        }
        if (type == HTT_T2H_TX_INSPECT_IND) {
            ++fTxInspectCount;
            continue;
        }
        if (type == HTT_T2H_TX_CREDIT_UPDATE_IND) {
            ++fTxCreditIndCount;
            continue;
        }
        if (type == 0x0e && payloadLength >= 12 && (payloadLength & 3) == 0) {
            __le32 id, status;
            memcpy(&id, fRxScratch + 4, sizeof(id));
            memcpy(&status, fRxScratch + 8, sizeof(status));
            if (le32_to_cpu(status) <= 2) completeManagement(le32_to_cpu(id), le32_to_cpu(status));
            continue;
        }
#endif
        if (payloadLength < 4) continue;
        if (type == HTT_T2H_RX_IND || type == HTT_T2H_RX_FRAG_IND ||
            type == HTT_T2H_RX_OFFLOAD_DELIVER_IND) {
            ++fRxIndicationCount;
            continue;
        }
        if (type != HTT_T2H_TX_COMPLETE) {
#if QCA_NATIVE_JOIN_TEST
            ++fOtherT2hCount;
            fLastOtherT2hType = type;
#endif
            continue;
        }
        const u32 numMsdu = fRxScratch[2];
        const u8 txStatus = static_cast<u8>(fRxScratch[1] & 7);
        if (numMsdu > 255 || payloadLength < 4 + numMsdu * sizeof(__le16)) continue;
        for (u32 i = 0; i < numMsdu; ++i) {
            __le16 rawId;
            memcpy(&rawId, fRxScratch + 4 + i * sizeof(rawId), sizeof(rawId));
            const u16 id = le16_to_cpu(rawId);
#if QCA_NATIVE_JOIN_TEST
            if (id >= 256) {
                if (numMsdu == 1 && txStatus <= 4)
                    completeManagement(id, txStatus);
                continue;
            }
#endif
            completeMsdu(id, txStatus);
        }
    }
    if (previousRxIndications != fRxIndicationCount ||
        previousInOrderBuffers != fRxInOrderBuffers ||
        previousInOrderInvalid != fRxInOrderInvalid
#if QCA_NATIVE_JOIN_TEST
        || previousRxInspectable != fRxInspectableCount
#endif
    ) {
        fRxIndDiagDirty = true;
    }
#if QCA_NATIVE_JOIN_TEST
    if (previousTxInspect != fTxInspectCount ||
        previousTxCreditInd != fTxCreditIndCount ||
        previousOtherT2h != fOtherT2hCount) {
        fRxEventDiagDirty = true;
    }
#endif
}

void QCAHTT::flushDiagnostics()
{
    if (fRxIndDiagDirty) {
        fRxIndDiagDirty = false;
        fPci->setDiagProp("QCAHttRxIndications", fRxIndicationCount);
        fPci->setDiagProp("QCAHttRxInOrderBuffers", fRxInOrderBuffers);
        fPci->setDiagProp("QCAHttRxInOrderInvalid", fRxInOrderInvalid);
#if QCA_NATIVE_JOIN_TEST
        fPci->setDiagProp("QCAHttRxInspectableCount", fRxInspectableCount);
        fPci->setDiagProp("QCAHttRxAmsduSubframes", fRxAmsduSubframes);
        fPci->setDiagProp("QCAHttRxEthEmitted", fRxEthEmitted);
        fPci->setDiagProp("QCAHttRxDropFw", fRxDropFw);
        fPci->setDiagProp("QCAHttRxDropAttn", fRxDropAttn);
        fPci->setDiagProp("QCAHttRxLastBadAttn", fRxLastBadAttn);
        fPci->setDiagProp("QCAHttRxDropFrag", fRxDropFrag);
        fPci->setDiagProp("QCAHttRxLastFrag", fRxLastFrag);
        fPci->setDiagProp("QCAHttRxDropChain", fRxDropChain);
        fPci->setDiagProp("QCAHttRxDropFmt", fRxDropFmt);
        fPci->setDiagProp("QCAHttRxLastBadFmt", fRxLastBadFmt);
#endif
    }
#if QCA_NATIVE_JOIN_TEST
    if (fRxEventDiagDirty) {
        fRxEventDiagDirty = false;
        fPci->setDiagProp("QCAHttTxInspectCount", fTxInspectCount);
        fPci->setDiagProp("QCAHttTxCreditIndCount", fTxCreditIndCount);
        fPci->setDiagProp("QCAHttOtherCount", fOtherT2hCount);
        fPci->setDiagProp("QCAHttLastOtherType", fLastOtherT2hType);
    }
    bool subDirty = false, doneDirty = false;
    u32 txSub = 0, qosTx = 0, txDone = 0, lastLen = 0, lastPrefetch = 0;
    u16 lastSubMsdu = 0, lastFlags1 = 0, lastDoneMsdu = 0;
    u8 lastFlags0 = 0, lastStatus = 0;
    if (fLock) {
        IOLockLock(fLock);
        if (fTxSubmitDiagDirty) {
            fTxSubmitDiagDirty = false;
            subDirty = true;
            txSub = fDataTxSubmitCount;
            qosTx = fQosTxCount;
            lastSubMsdu = fLastTxSubmitMsdu;
            lastLen = fLastTxLen;
            lastPrefetch = fLastTxPrefetch;
            lastFlags0 = fLastTxFlags0;
            lastFlags1 = fLastTxFlags1;
        }
        if (fTxDoneDiagDirty) {
            fTxDoneDiagDirty = false;
            doneDirty = true;
            txDone = fDataTxCompleteCount;
            lastDoneMsdu = fLastTxDoneMsdu;
            lastStatus = fLastTxDoneStatus;
        }
        IOLockUnlock(fLock);
    }
    if (subDirty) {
        fPci->setDiagProp("QCAHttTxSubmitted", txSub);
        fPci->setDiagProp("QCAHttQosTxCount", qosTx);
        fPci->setDiagProp("QCAHttTxSubmitMsdu", lastSubMsdu);
        fPci->setDiagProp("QCAHttLastTxLen", lastLen);
        fPci->setDiagProp("QCAHttLastTxPrefetch", lastPrefetch);
        fPci->setDiagProp("QCAHttLastTxFlags0", lastFlags0);
        fPci->setDiagProp("QCAHttLastTxFlags1", lastFlags1);
    }
    if (doneDirty) {
        fPci->setDiagProp("QCAHttTxCompleted", txDone);
        fPci->setDiagProp("QCAHttLastTxMsduId", lastDoneMsdu);
        fPci->setDiagProp("QCAHttLastTxStatus", lastStatus);
    }
#endif
}
