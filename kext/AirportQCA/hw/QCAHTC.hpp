//
//  QCAHTC.hpp
//  AirportQCA - Qualcomm Atheros QCA9377 Native macOS Driver
//
//  Host-Target Communication (HTC) messaging and credit flow control.
//

#ifndef _QCA_HTC_HPP_
#define _QCA_HTC_HPP_

#include "../include/qca_compat.h"
#include "../include/qca_hw.h"
#include <IOKit/IOLib.h>

class QCAPCIDevice;

/* Maximum size of an HTC frame (header plus payload) and the number of
   frames that can be held for an endpoint while another endpoint is
   being served. On the QCA6174 family the HTC control endpoint and the
   HTT data endpoint share CE1, so a frame for one endpoint can arrive
   while the other endpoint is being polled. */
#define HTC_FRAME_MAX       4096
#define HTC_PENDING_SLOTS   16

class QCAHTC {
public:
    QCAHTC(QCAPCIDevice *pci);
    ~QCAHTC();

    bool init();
    bool connectService(u16 serviceId, u8 *assignedEndpoint = nullptr);
    bool start();

    int send(u8 epId, void *buf, u32 len);
    int recv(u8 epId, void *buf, u32 *len);

    u8 getEndpointForService(u16 serviceId) const;
    u32 getCredits(u8 epId) const {
        if (epId < ATH10K_HTC_EP_COUNT) return fCredits[epId];
        return 0;
    }

private:
    /* A frame that arrived on an endpoint's Copy Engine but belongs to
       a different endpoint. */
    struct PendingFrame {
        u16 len;
        u8 data[HTC_FRAME_MAX];
    };

    void drainCreditsFromTrailer(const u8 *trailer, u32 trailerLen);
    bool processRxFrame(const u8 *frame, u32 frameLength, u8 *outEid, u32 *payloadLength);
    bool queuePending(u8 eid, const u8 *payload, u32 payloadLength);
    bool takePending(u8 eid, void *buf, u32 *len);

    QCAPCIDevice *fPci;
    u32 fCredits[ATH10K_HTC_EP_COUNT];
    bool fCreditFlowEnabled[ATH10K_HTC_EP_COUNT];
    bool fConnected[ATH10K_HTC_EP_COUNT];
    u16 fService[ATH10K_HTC_EP_COUNT];
    u16 fMaxMessage[ATH10K_HTC_EP_COUNT];
    u8 fPipeOut[ATH10K_HTC_EP_COUNT];
    u8 fPipeIn[ATH10K_HTC_EP_COUNT];
    u8 fSequence[ATH10K_HTC_EP_COUNT];
    u16 fTotalCredits;
    u16 fCreditSize;

    PendingFrame *fPending[ATH10K_HTC_EP_COUNT][HTC_PENDING_SLOTS];
    u8 fPendingCount[ATH10K_HTC_EP_COUNT];
    u8 *fTxScratch;
    u8 *fRxScratch;
    IOLock *fLock;
};

#endif /* _QCA_HTC_HPP_ */
