//
// QCAHTC.cpp - HTC control and endpoint transport for QCA9377.
//
#include "QCAHTC.hpp"
#include "QCAPCIDevice.hpp"
#include "QCACopyEngine.hpp"

static const u16 HTC_MSG_READY = 1;
static const u16 HTC_MSG_CONNECT_SERVICE = 2;
static const u16 HTC_MSG_CONNECT_SERVICE_RESP = 3;
static const u16 HTC_MSG_SETUP_COMPLETE_EX = 5;
static const u8 HTC_TX_FLAG_NEED_CREDIT_UPDATE = 1U << 0;
static const u8 HTC_RX_FLAG_TRAILER_PRESENT = 1U << 1;
static const u8 HTC_RECORD_CREDITS = 1;
static const u16 HTC_CONN_DISABLE_CREDIT_FLOW = 1U << 3;
static const u16 HTC_CONN_RECV_ALLOC_SHIFT = 8;

struct __attribute__((packed)) htc_control_header { __le16 messageId; };
struct __attribute__((packed)) htc_ready_message {
    __le16 credits;
    __le16 creditSize;
    u8 maxEndpoints;
    u8 pad;
};
struct __attribute__((packed)) htc_connect_request {
    __le16 serviceId;
    __le16 flags;
    u8 pad[2];
};
struct __attribute__((packed)) htc_connect_response {
    __le16 serviceId;
    u8 status;
    u8 endpoint;
    __le16 maxMessageSize;
};
struct __attribute__((packed)) htc_setup_complete_extended {
    u8 pad[2];
    __le32 flags;
    u8 maxMessagesPerBundle;
    u8 reserved[3];
};
struct __attribute__((packed)) htc_record_hdr {
    u8 id;
    u8 len;
    u8 pad0;
    u8 pad1;
};
struct __attribute__((packed)) htc_credit_report {
    u8 eid;
    u8 credits;
    u8 pad0;
    u8 pad1;
};

QCAHTC::QCAHTC(QCAPCIDevice *pci)
    : fPci(pci), fTotalCredits(0), fCreditSize(0),
      fTxScratch(static_cast<u8 *>(IOMalloc(HTC_FRAME_MAX))),
      fRxScratch(static_cast<u8 *>(IOMalloc(HTC_FRAME_MAX))),
      fLock(IOLockAlloc())
{
    memset(fCredits, 0, sizeof(fCredits));
    memset(fCreditFlowEnabled, 0, sizeof(fCreditFlowEnabled));
    memset(fConnected, 0, sizeof(fConnected));
    memset(fService, 0, sizeof(fService));
    memset(fMaxMessage, 0, sizeof(fMaxMessage));
    memset(fPipeOut, 0, sizeof(fPipeOut));
    memset(fPipeIn, 0, sizeof(fPipeIn));
    memset(fSequence, 0, sizeof(fSequence));
    memset(fPending, 0, sizeof(fPending));
    memset(fPendingCount, 0, sizeof(fPendingCount));
}

QCAHTC::~QCAHTC()
{
    for (u32 ep = 0; ep < ATH10K_HTC_EP_COUNT; ++ep) {
        for (u32 slot = 0; slot < HTC_PENDING_SLOTS; ++slot) {
            if (fPending[ep][slot]) {
                IOFree(fPending[ep][slot], sizeof(PendingFrame));
                fPending[ep][slot] = nullptr;
            }
        }
    }
    if (fTxScratch) { IOFree(fTxScratch, HTC_FRAME_MAX); fTxScratch = nullptr; }
    if (fRxScratch) { IOFree(fRxScratch, HTC_FRAME_MAX); fRxScratch = nullptr; }
    if (fLock) { IOLockFree(fLock); fLock = nullptr; }
}

u8 QCAHTC::getEndpointForService(u16 serviceId) const
{
    for (u8 ep = 0; ep < ATH10K_HTC_EP_COUNT; ++ep) {
        if (fConnected[ep] && fService[ep] == serviceId) return ep;
    }
    return 0xFF;
}

bool QCAHTC::init()
{
    if (!fLock || !fTxScratch || !fRxScratch) return false;
    QCACopyEngine *ce = fPci->getCopyEngine();
    if (!ce) return false;
    u32 length = HTC_FRAME_MAX;
    int retry = 3000;
    while (retry-- > 0 && ce->recv(1, fRxScratch, &length) != 0) {
        length = HTC_FRAME_MAX;
        qca_mdelay(1);
    }
    if (retry <= 0 || length < sizeof(struct ath10k_htc_hdr) + sizeof(htc_control_header) + sizeof(htc_ready_message)) {
        qca_err("Timed out waiting for HTC_READY");
        return false;
    }
    struct ath10k_htc_hdr *transport = (struct ath10k_htc_hdr *)fRxScratch;
    struct htc_control_header *control = (struct htc_control_header *)(fRxScratch + sizeof(*transport));
    struct htc_ready_message *ready = (struct htc_ready_message *)(control + 1);
    if (transport->eid != ATH10K_HTC_EP_0 || le16_to_cpu(control->messageId) != HTC_MSG_READY) {
        qca_err("Invalid HTC_READY message (eid %u msg %u)",
                transport->eid, le16_to_cpu(control->messageId));
        return false;
    }
    fTotalCredits = le16_to_cpu(ready->credits);
    fCreditSize = le16_to_cpu(ready->creditSize);
    if (!fCreditSize || !fTotalCredits || !ready->maxEndpoints ||
        ready->maxEndpoints > ATH10K_HTC_EP_COUNT) {
        qca_err("Invalid HTC_READY resources (credits=%u creditSize=%u maxEp=%u)",
                fTotalCredits, fCreditSize, ready->maxEndpoints);
        return false;
    }
    fConnected[ATH10K_HTC_EP_0] = true;
    fCreditFlowEnabled[ATH10K_HTC_EP_0] = false;
    fMaxMessage[ATH10K_HTC_EP_0] = 256;
    fPipeOut[ATH10K_HTC_EP_0] = 0;
    fPipeIn[ATH10K_HTC_EP_0] = 1;
    fPci->setDiagProp("QCAHtcCredits", fTotalCredits);
    fPci->setDiagProp("QCAHtcCreditSz", fCreditSize);
    fPci->setDiagProp("QCAHtcMaxEp", ready->maxEndpoints);
    qca_info("HTC_READY: credits %u, credit size %u, endpoints %u",
             fTotalCredits, fCreditSize, ready->maxEndpoints);
    return true;
}

bool QCAHTC::connectService(u16 serviceId, u8 *assignedEndpoint)
{
    if (!fLock || !fRxScratch || serviceId == 0) return false;
    const u8 existing = getEndpointForService(serviceId);
    if (existing != 0xFF) {
        if (assignedEndpoint) *assignedEndpoint = existing;
        return true;
    }
    QCACopyEngine *ce = fPci->getCopyEngine();
    if (!ce) return false;

    /* Upstream ath10k_htc_get_credit_allocation grants all target transmit
       credits to WMI_CONTROL and disables credit flow control for all other
       services on PCIe. */
    const bool enableFlowCtrl = (serviceId == ATH10K_SERVICE_WMI_CONTROL);
    const u8 txAlloc = enableFlowCtrl
        ? (fTotalCredits <= 0xFFU ? (u8)fTotalCredits : 0xFFU)
        : 0U;
    const u16 flags = (u16)(((u16)txAlloc << HTC_CONN_RECV_ALLOC_SHIFT) |
                            (enableFlowCtrl ? 0U : HTC_CONN_DISABLE_CREDIT_FLOW));

    u8 request[sizeof(struct ath10k_htc_hdr) + sizeof(htc_control_header) + sizeof(htc_connect_request)] = {};
    struct ath10k_htc_hdr *transport = (struct ath10k_htc_hdr *)request;
    struct htc_control_header *control = (struct htc_control_header *)(request + sizeof(*transport));
    struct htc_connect_request *body = (struct htc_connect_request *)(control + 1);
    transport->eid = ATH10K_HTC_EP_0;
    transport->len = cpu_to_le16(sizeof(*control) + sizeof(*body));
    control->messageId = cpu_to_le16(HTC_MSG_CONNECT_SERVICE);
    body->serviceId = cpu_to_le16(serviceId);
    body->flags = cpu_to_le16(flags);
    if (ce->send(0, request, sizeof(request)) != 0) return false;

    int retry = 3000;
    bool gotResponse = false;
    u8 eid = ATH10K_HTC_EP_COUNT;
    u8 status = 0xFF;
    u16 respServiceId = 0;
    u16 maxMessageSize = 0;

    while (retry-- > 0) {
        u32 responseLength = HTC_FRAME_MAX;
        if (ce->recv(1, fRxScratch, &responseLength) != 0) {
            qca_mdelay(1);
            continue;
        }
        u8 rxEid = 0;
        u32 payloadLength = 0;
        if (!processRxFrame(fRxScratch, responseLength, &rxEid, &payloadLength)) continue;
        if (payloadLength == 0) continue;
        if (rxEid != ATH10K_HTC_EP_0) {
            queuePending(rxEid, fRxScratch + sizeof(struct ath10k_htc_hdr), payloadLength);
            continue;
        }
        if (payloadLength < sizeof(htc_control_header) + sizeof(htc_connect_response)) continue;
        struct htc_control_header *rc = (struct htc_control_header *)(fRxScratch + sizeof(struct ath10k_htc_hdr));
        struct htc_connect_response *rb = (struct htc_connect_response *)(rc + 1);
        if (le16_to_cpu(rc->messageId) != HTC_MSG_CONNECT_SERVICE_RESP) continue;
        respServiceId = le16_to_cpu(rb->serviceId);
        status = rb->status;
        eid = rb->endpoint;
        maxMessageSize = le16_to_cpu(rb->maxMessageSize);
        gotResponse = true;
        break;
    }
    if (!gotResponse || respServiceId != serviceId || status != 0 ||
        eid == ATH10K_HTC_EP_0 || eid >= ATH10K_HTC_EP_COUNT ||
        fConnected[eid] || maxMessageSize == 0) {
        qca_err("HTC service 0x%04x connect failed (got=%u eid=%u status=%u maxMsg=%u)",
                serviceId, gotResponse ? 1U : 0U, eid, status, maxMessageSize);
        return false;
    }

    u8 ulPipe = 0, dlPipe = 0;
    if (!fPci->mapServiceToPipe(serviceId, &ulPipe, &dlPipe)) {
        qca_err("Unsupported HTC service 0x%04x", serviceId);
        return false;
    }

    fConnected[eid] = true;
    fService[eid] = serviceId;
    fMaxMessage[eid] = maxMessageSize;
    fPipeOut[eid] = ulPipe;
    fPipeIn[eid] = dlPipe;
    fCreditFlowEnabled[eid] = enableFlowCtrl;
    fCredits[eid] = txAlloc;
    if (assignedEndpoint) *assignedEndpoint = eid;
    if (serviceId == ATH10K_SERVICE_WMI_CONTROL) fPci->setDiagProp("QCAHtcWmiEp", eid);
    else if (serviceId == ATH10K_SERVICE_HTT_DATA) fPci->setDiagProp("QCAHtcHttEp", eid);
    qca_info("HTC service 0x%04x connected at endpoint %u (ul ce%u dl ce%u credits %u maxMsg %u)",
             serviceId, eid, ulPipe, dlPipe, txAlloc, maxMessageSize);
    return true;
}

bool QCAHTC::start()
{
    u8 request[sizeof(struct ath10k_htc_hdr) + sizeof(htc_control_header) + sizeof(htc_setup_complete_extended)] = {};
    struct ath10k_htc_hdr *transport = (struct ath10k_htc_hdr *)request;
    struct htc_control_header *control = (struct htc_control_header *)(request + sizeof(*transport));
    transport->eid = ATH10K_HTC_EP_0;
    control->messageId = cpu_to_le16(HTC_MSG_SETUP_COMPLETE_EX);
    transport->len = cpu_to_le16(sizeof(*control) + sizeof(struct htc_setup_complete_extended));
    /* On PCIe ath10k leaves setup_complete_ext flags and bundle count 0
       (RX bundling in setup_complete_ext is SDIO-only). */
    struct htc_setup_complete_extended *extended = (struct htc_setup_complete_extended *)(control + 1);
    extended->flags = 0;
    extended->maxMessagesPerBundle = 0;
    QCACopyEngine *ce = fPci->getCopyEngine();
    return ce && ce->send(0, request, sizeof(request)) == 0;
}

void QCAHTC::drainCreditsFromTrailer(const u8 *trailer, u32 trailerLen)
{
    u32 offset = 0;
    while (offset + sizeof(htc_record_hdr) <= trailerLen) {
        htc_record_hdr rec;
        memcpy(&rec, trailer + offset, sizeof(rec));
        offset += sizeof(rec);
        if (rec.len > trailerLen - offset) break;
        if (rec.id == HTC_RECORD_CREDITS) {
            u32 count = rec.len / sizeof(htc_credit_report);
            for (u32 i = 0; i < count; ++i) {
                htc_credit_report rpt;
                memcpy(&rpt, trailer + offset + i * sizeof(rpt), sizeof(rpt));
                if (rpt.eid < ATH10K_HTC_EP_COUNT) {
                    fCredits[rpt.eid] += rpt.credits;
                }
            }
        }
        offset += rec.len;
    }
}

bool QCAHTC::processRxFrame(const u8 *frame, u32 frameLength, u8 *outEid, u32 *payloadLength)
{
    if (!frame || frameLength < sizeof(struct ath10k_htc_hdr)) return false;
    const struct ath10k_htc_hdr *header = (const struct ath10k_htc_hdr *)frame;
    const u8 eid = header->eid;
    if (eid >= ATH10K_HTC_EP_COUNT) return false;
    u32 rawLen = le16_to_cpu(header->len);
    if (rawLen > frameLength - sizeof(*header)) return false;

    if (header->flags & HTC_RX_FLAG_TRAILER_PRESENT) {
        const u32 trailerLen = header->control0;
        if (trailerLen < sizeof(htc_record_hdr) || trailerLen > rawLen) return false;
        const u8 *trailer = frame + sizeof(*header) + rawLen - trailerLen;
        drainCreditsFromTrailer(trailer, trailerLen);
        rawLen -= trailerLen;
    }
    *outEid = eid;
    *payloadLength = rawLen;
    return true;
}

int QCAHTC::send(u8 epId, void *buf, u32 len)
{
    if (!fLock || !fTxScratch || !fRxScratch) return -1;
    if (epId >= ATH10K_HTC_EP_COUNT || !fConnected[epId] || !buf ||
        len > fMaxMessage[epId]) return -1;
    if (len + sizeof(struct ath10k_htc_hdr) > HTC_FRAME_MAX) return -1;

    QCACopyEngine *ce = fPci->getCopyEngine();
    if (!ce) return -1;

    IOLockLock(fLock);
    const u32 totalLen = len + (u32)sizeof(struct ath10k_htc_hdr);
    const u32 creditsNeeded = (fCreditFlowEnabled[epId] && fCreditSize > 0)
        ? ((totalLen + fCreditSize - 1U) / fCreditSize)
        : 0U;

    if (fCreditFlowEnabled[epId] && fCredits[epId] < creditsNeeded) {
        /* Reports can arrive on the endpoint's RX pipe or the control pipe. */
        const u8 pipe = fPipeIn[epId];
        const u8 controlPipe = fPipeIn[ATH10K_HTC_EP_0];
        for (int attempt = 0; attempt < 250 && fCredits[epId] < creditsNeeded; ++attempt) {
            u32 frameLen = HTC_FRAME_MAX;
            if (ce->recv(pipe, fRxScratch, &frameLen) == 0 ||
                (pipe != controlPipe && ce->recv(controlPipe, fRxScratch, &frameLen) == 0)) {
                u8 rxEid = 0;
                u32 payloadLen = 0;
                if (processRxFrame(fRxScratch, frameLen, &rxEid, &payloadLen) && payloadLen > 0) {
                    queuePending(rxEid, fRxScratch + sizeof(struct ath10k_htc_hdr), payloadLen);
                }
            } else {
                IOLockUnlock(fLock);
                qca_mdelay(1);
                IOLockLock(fLock);
            }
        }
        if (fCredits[epId] < creditsNeeded) {
            IOLockUnlock(fLock);
            qca_err("HTC ep %u out of credits (need %u have %u)", epId, creditsNeeded, fCredits[epId]);
            return -1;
        }
    }

    if (fCreditFlowEnabled[epId]) fCredits[epId] -= creditsNeeded;

    struct ath10k_htc_hdr *header = (struct ath10k_htc_hdr *)fTxScratch;
    memset(header, 0, sizeof(*header));
    header->eid = epId;
    if (fCreditFlowEnabled[epId] && fCredits[epId] <= 2) {
        header->flags = HTC_TX_FLAG_NEED_CREDIT_UPDATE;
    }
    header->len = cpu_to_le16(len);
    header->control1 = fSequence[epId]++;
    memcpy(fTxScratch + sizeof(*header), buf, len);
    bool submitted = false;
    const int ret = ce->send(fPipeOut[epId], fTxScratch, totalLen, &submitted);
    if (ret != 0 && !submitted && fCreditFlowEnabled[epId]) {
        fCredits[epId] += creditsNeeded;
    }
    IOLockUnlock(fLock);
    return ret;
}

/* Queue a stripped payload that arrived on an endpoint's Copy Engine but
   belongs to a different endpoint. */
bool QCAHTC::queuePending(u8 eid, const u8 *payload, u32 payloadLength)
{
    if (eid >= ATH10K_HTC_EP_COUNT) return false;
    if (fPendingCount[eid] >= HTC_PENDING_SLOTS) return false;
    if (payloadLength > HTC_FRAME_MAX) return false;

    auto *slot = static_cast<PendingFrame *>(IOMalloc(sizeof(PendingFrame)));
    if (!slot) return false;
    if (payloadLength > 0 && payload) {
        memcpy(slot->data, payload, payloadLength);
    }
    slot->len = (u16)payloadLength;
    fPending[eid][fPendingCount[eid]] = slot;
    fPendingCount[eid]++;
    return true;
}

/* Hand a queued frame to its endpoint. */
bool QCAHTC::takePending(u8 eid, void *buf, u32 *len)
{
    if (eid >= ATH10K_HTC_EP_COUNT || fPendingCount[eid] == 0) return false;

    PendingFrame *slot = fPending[eid][0];
    if (!slot || slot->len > *len) return false;

    if (slot->len > 0) memcpy(buf, slot->data, slot->len);
    *len = slot->len;
    IOFree(slot, sizeof(PendingFrame));

    for (u8 i = 1; i < fPendingCount[eid]; i++)
        fPending[eid][i - 1] = fPending[eid][i];
    fPendingCount[eid]--;
    fPending[eid][fPendingCount[eid]] = nullptr;
    return true;
}

int QCAHTC::recv(u8 epId, void *buf, u32 *len)
{
    if (!fLock || !fRxScratch) return -1;
    if (epId >= ATH10K_HTC_EP_COUNT || !fConnected[epId] || !buf || !len) return -1;

    IOLockLock(fLock);
    /* A frame that was already received for this endpoint. */
    if (takePending(epId, buf, len)) {
        IOLockUnlock(fLock);
        return 0;
    }

    QCACopyEngine *ce = fPci->getCopyEngine();
    if (!ce) {
        IOLockUnlock(fLock);
        return -1;
    }

    /* Several endpoints can share one Copy Engine (on the QCA6174
       family the HTT data and the HTC control endpoint share CE1), so
       a frame for another endpoint is queued for its owner instead of
       being dropped. */
    for (int attempt = 0; attempt <= HTC_PENDING_SLOTS * 2; ++attempt) {
        u32 frameLength = HTC_FRAME_MAX;
        if (ce->recv(fPipeIn[epId], fRxScratch, &frameLength) != 0) {
            IOLockUnlock(fLock);
            return -1;
        }
        u8 rxEid = 0;
        u32 payloadLength = 0;
        if (!processRxFrame(fRxScratch, frameLength, &rxEid, &payloadLength)) {
            IOLockUnlock(fLock);
            return -1;
        }
        if (payloadLength == 0) continue; /* credit-only trailer frame */
        if (rxEid == epId) {
            if (payloadLength > *len) {
                IOLockUnlock(fLock);
                return -1;
            }
            memcpy(buf, fRxScratch + sizeof(struct ath10k_htc_hdr), payloadLength);
            *len = payloadLength;
            IOLockUnlock(fLock);
            return 0;
        }

        if (!queuePending(rxEid, fRxScratch + sizeof(struct ath10k_htc_hdr), payloadLength)) {
            IOLockUnlock(fLock);
            return -1;
        }
    }
    IOLockUnlock(fLock);
    return -1;
}
