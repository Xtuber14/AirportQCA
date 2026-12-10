//
//  QCAHTT.hpp
//  AirportQCA - Qualcomm Atheros QCA9377 Native macOS Driver
//
//  Host-Target Transport (HTT) data plane framing for QCA9377.
//

#ifndef _QCA_HTT_HPP_
#define _QCA_HTT_HPP_

#include "../include/qca_compat.h"
#include "../include/qca_hw.h"
#include "QCAHTTRx.hpp"
#include <sys/kpi_mbuf.h>
#include <IOKit/IOBufferMemoryDescriptor.h>
#include <IOKit/IOLib.h>

class QCAPCIDevice;

struct htt_tx_fragment32 { __le32 address; __le32 length; } __attribute__((packed));
struct htt_tx_descriptor {
    u8 flags0;
    __le16 flags1;
    __le16 length;
    __le16 msduId;
    __le32 fragmentsAddress;
    __le32 peerId;
} __attribute__((packed));
struct htt_tx_buffer {
    htt_tx_fragment32 fragments[2];
    ath10k_htc_hdr htc;
    u8 commandType;
    htt_tx_descriptor descriptor;
    u8 packet[0];
} __attribute__((packed, aligned(4)));

class QCAHTT {
public:
    QCAHTT(QCAPCIDevice *pci);
    ~QCAHTT();

    bool init();
    void setEndpoint(u8 eid) { fEndpoint = eid; }
    UInt32 transmitPacket(mbuf_t m, u8 vdevId = 0);
    int transmitRaw80211(mbuf_t m);
#if QCA_NATIVE_JOIN_TEST
    IOReturn transmitEthernetFrame(const uint8_t *frame, u32 length, u8 vdevId,
                                   bool noEncrypt, u16 *outMsduId = nullptr);
    int transmitStationManagement(const uint8_t *frame, uint32_t length, u8 vdevId);
    bool managementTransmitPending();
    void setStationQosEnabled(bool enabled);
    void recordEthEmitted() { ++fRxEthEmitted; fRxIndDiagDirty = true; }
#endif
    void receivePackets();
    void flushDiagnostics();

private:
    static constexpr size_t kTxPoolSlotSize = 2048;
    int transmit(mbuf_t m, bool raw80211, u8 vdevId = 0);
    int transmitInternal(const uint8_t *bytes, mbuf_t m, u32 packetLength,
                         bool raw80211, bool noEncrypt, u8 vdevId, u16 *outMsduId);
    void completeMsdu(u16 msduId, u8 txStatus);
#if QCA_NATIVE_JOIN_TEST
    static constexpr size_t kMaxAmsduSubframes = 8;
    struct SplitAmsduSlot {
        u8 bytes[QCAHTTRx::kBufferSize - QCAHTTRx::kPayloadOffset];
        u16 length = 0;
        u16 peer = 0;
        u8 vdev = 0;
        QCAHTTRx::Decap format = QCAHTTRx::Decap::NativeWifi;
        bool encrypted = false;
        bool isFirstMsdu = false;
    };
    void completeManagement(u32 id, u32 status);
    IOBufferMemoryDescriptor *fManagementDMA = nullptr;
    SplitAmsduSlot *fSplitAmsdu = nullptr;
    u8 fSplitAmsduCount = 0;
    u16 fSplitChainPeer = 0;
    u8 fSplitChainVdev = 0;
    bool fSplitChainEncrypted = false;
    u16 fManagementId = 255;
    u8 fManagementSequence = 0;
    u32 fRxInspectableCount = 0;
    u32 fRxAmsduSubframes = 0;
    u32 fRxEthEmitted = 0;
    u32 fRxDropFw = 0;
    u32 fRxDropAttn = 0;
    u32 fRxLastBadAttn = 0;
    u32 fRxDropFrag = 0;
    u32 fRxLastFrag = 0;
    u32 fRxDropChain = 0;
    u32 fRxDropFmt = 0;
    u32 fRxLastBadFmt = 0;
    u32 fDataTxSubmitCount = 0;
    u32 fQosTxCount = 0;
    u32 fDataTxCompleteCount = 0;
    u32 fTxInspectCount = 0;
    u32 fTxCreditIndCount = 0;
    u32 fOtherT2hCount = 0;
    u32 fLastOtherT2hType = 0;
    bool fStationQos = false;
    u16 fLastTxSubmitMsdu = 0;
    u32 fLastTxLen = 0;
    u32 fLastTxPrefetch = 0;
    u8  fLastTxFlags0 = 0;
    u16 fLastTxFlags1 = 0;
    u16 fLastTxDoneMsdu = 0;
    u8  fLastTxDoneStatus = 0;
    bool fTxSubmitDiagDirty = false;
    bool fTxDoneDiagDirty = false;
    bool fRxEventDiagDirty = false;
#endif
    bool postRxBuffers(uint16_t count);
    bool recycleRxIndication(const u8 *message, size_t length, uint16_t &count);

    QCAPCIDevice *fPci;
    u8 fEndpoint;
    u16 fNextMsduId;
    IOLock *fLock;
    bool fSlotInUse[256];
    IOBufferMemoryDescriptor *fTxPool[256];
    IOBufferMemoryDescriptor *fPending[256];
    IOBufferMemoryDescriptor *fRxRingMemory;
    IOBufferMemoryDescriptor *fRxBufferMemory;
    IOBufferMemoryDescriptor *fRxIndexMemory;
    QCAHTTRx::BufferPool fRxPool;
    u64 fRxBufferAddress;
    uint16_t fRxFillIndex;
    u32 fRxIndicationCount;
    u32 fRxInOrderBuffers;
    u32 fRxInOrderInvalid;
    bool fRxIndDiagDirty = false;
    u8 *fRxScratch;
};

#endif /* _QCA_HTT_HPP_ */
