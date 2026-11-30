//
//  QCACopyEngine.hpp
//  AirportQCA - Qualcomm Atheros QCA9377 Native macOS Driver
//
//  Copy Engine (CE) DMA ring management for QCA9377.
//

#ifndef _QCA_COPY_ENGINE_HPP_
#define _QCA_COPY_ENGINE_HPP_

#include "../include/qca_compat.h"
#include "../include/qca_hw.h"
#include "../include/qca_regs.h"

#include <IOKit/IOBufferMemoryDescriptor.h>
#include <IOKit/IOLocks.h>

class QCAPCIDevice;

struct CEPipeConfig {
    u32 pipeNum;
    u32 srcEntries;
    u32 destEntries;
    u32 maxBufSize;
};

class QCACopyEngine {
public:
    QCACopyEngine(QCAPCIDevice *pci);
    ~QCACopyEngine();

    bool initPipes();
    void startPipes();
    void haltPipes();
    void stopPipes();
    void enableRxInterrupts();
    void clearRxInterrupts();
    bool hasRxPending() const;
    void flushDiagnostics();

    /* Destination RX buffer posting and diagnostics (ath10k_ce_rx_post_buf). */
    bool rxPostBuffers(u32 pipeId, u32 count);
    u32  rxPendingCount(u32 pipeId) const;
    void dumpPipeState(const char *tag, u32 pipeId);

    /* Buffer Send / Receive over CE */
    int send(u32 pipeId, void *buf, u32 len, bool *submitted = nullptr,
             u16 descriptorFlags = CE_DESC_META_DATA_BMI);
    int recv(u32 pipeId, void *buf, u32 *len);

    /* Diagnostic window (CE7): move data between the host and the
       target's address space before the operational firmware runs.
       ath10k_pci_diag_read_mem / ath10k_pci_diag_write_mem. */
    int diagReadMem(u32 targetAddr, void *buf, u32 len);
    int diagWriteMem(u32 targetAddr, const void *buf, u32 len);

private:
    struct CEPipe {
        u32 pipeId;
        u32 baseOffset;
        u32 srcEntries;
        u32 destEntries;
        u32 maxBufSize;

        IOBufferMemoryDescriptor *srcRingMem;
        IOBufferMemoryDescriptor *dstRingMem;
        IOBufferMemoryDescriptor *dstBufferMem;

        struct ce_desc *srcRing;
        struct ce_desc *dstRing;
        UInt8 *dstBuffer;

        dma_addr_t srcRingPhys;
        dma_addr_t dstRingPhys;
        dma_addr_t dstBufferPhys;

        /* Buffer of the transfer that is still in flight. ath10k keeps
           the request buffer mapped until the BMI response has arrived;
           the buffer is released when the next transfer is posted. */
            IOBufferMemoryDescriptor *srcBounceMem;
        UInt8 *srcBounce;
        dma_addr_t srcBouncePhys;
        bool srcBounceBusy;

        u32 srcWrIdx;
        u32 srcRdIdx;
        u32 dstWrIdx;
        u32 dstRdIdx;
    };

    QCAPCIDevice *fPci;
    CEPipe fPipes[CE_COUNT];
    IOLock *fSendLocks[CE_COUNT];
    u32 fLastSendWrIdx = 0;
    u32 fLastStallPipe = UINT32_MAX;
    bool fSendDiagDirty = false;
    bool fStallDiagDirty = false;


    /* Diagnostic window helpers (CE7). */
    int diagSendRaw(u32 addr, u32 len, u32 flags);
    int diagPostDest(u32 addr);
    int diagWaitRecv(u32 len);
};

#endif /* _QCA_COPY_ENGINE_HPP_ */
