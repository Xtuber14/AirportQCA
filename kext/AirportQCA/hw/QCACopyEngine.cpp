//
//  QCACopyEngine.cpp
//  AirportQCA - Qualcomm Atheros QCA9377 Native macOS Driver
//

#include "QCACopyEngine.hpp"
#include "QCAPCIDevice.hpp"

/* QCA9377 Pipe Offsets */
static const u32 ce_base_addresses[CE_COUNT] = {
    CE0_BASE_ADDRESS,
    CE1_BASE_ADDRESS,
    CE2_BASE_ADDRESS,
    CE3_BASE_ADDRESS,
    CE4_BASE_ADDRESS,
    CE5_BASE_ADDRESS,
    CE6_BASE_ADDRESS,
    CE7_BASE_ADDRESS
};

/* Host pipe layout used by ath10k for QCA6174/QCA9377 PCI. */
static const CEPipeConfig qca9377_ce_configs[CE_COUNT] = {
    { 0, 16, 0, 256 },       /* BMI/HTC host to target */
    { 1, 0, 512, 2048 },     /* HTC/HTT target to host */
    { 2, 0, 128, 2048 },     /* WMI events */
    { 3, 32, 0, 2048 },     /* WMI commands */
    { 4, 8192, 0, 256 },    /* HTT messages */
    { 5, 0, 0, 0 },          /* QCA6174: CE5 is used by the target itself */
    { 6, 0, 0, 0 },
    { 7, 2, 2, 2048 }       /* diagnostic window */
};

QCACopyEngine::QCACopyEngine(QCAPCIDevice *pci)
    : fPci(pci)
{
    memset(fPipes, 0, sizeof(fPipes));
    for (int i = 0; i < CE_COUNT; ++i) {
        fSendLocks[i] = IOLockAlloc();
    }
}

QCACopyEngine::~QCACopyEngine()
{
    stopPipes();
    for (int i = 0; i < CE_COUNT; ++i) {
        if (fSendLocks[i]) {
            IOLockFree(fSendLocks[i]);
            fSendLocks[i] = nullptr;
        }
    }
}

bool QCACopyEngine::initPipes()
{
    qca_info("Initializing Copy Engine pipes with QCA9377 overrides");

    for (int i = 0; i < CE_COUNT; i++) {
        CEPipe &pipe = fPipes[i];
        const CEPipeConfig &cfg = qca9377_ce_configs[i];

        pipe.pipeId = cfg.pipeNum;
        pipe.baseOffset = ce_base_addresses[i];
        pipe.srcEntries = cfg.srcEntries;
        pipe.destEntries = cfg.destEntries;
        pipe.maxBufSize = cfg.maxBufSize;

        /* Allocate Source Ring if entries > 0 */
        if (pipe.srcEntries > 0) {
            size_t ringSize = pipe.srcEntries * sizeof(struct ce_desc);
            pipe.srcRingMem = IOBufferMemoryDescriptor::inTaskWithPhysicalMask(
                kernel_task,
                kIODirectionInOut | kIOMemoryHostPhysicallyContiguous,
                ringSize,
                0x00000000FFFFFFFFULL /* 32-bit DMA Mask */
            );
            if (!pipe.srcRingMem) {
                qca_err("Failed to allocate CE%d SRC ring", i);
                return false;
            }
            if (pipe.srcRingMem->prepare() != kIOReturnSuccess) return false;
            pipe.srcRing = (struct ce_desc*)pipe.srcRingMem->getBytesNoCopy();
            IOByteCount srcSegLen = 0;
            pipe.srcRingPhys = pipe.srcRingMem->getPhysicalSegment(0, &srcSegLen);
            if (!pipe.srcRing || !pipe.srcRingPhys || srcSegLen < ringSize ||
                pipe.srcRingPhys + ringSize > 0x100000000ULL) {
                qca_err("CE%d SRC ring DMA segment invalid (phys=0x%llx seg=%llu req=%zu)",
                        i, (unsigned long long)pipe.srcRingPhys,
                        (unsigned long long)srcSegLen, ringSize);
                return false;
            }
            memset(pipe.srcRing, 0, ringSize);
            /* The CE descriptors must carry the address the device sees
               on the bus. This is an Intel host without a PCIe IOMMU, so
               the CPU physical address is the bus address; the value is
               recorded so a mismatch is visible in the next boot. */
            char key[32];
            snprintf(key, sizeof(key), "QCACe%dSrcPhys", i);
            fPci->setDiagProp(key, (u32)pipe.srcRingPhys);

            pipe.srcBounceMem = IOBufferMemoryDescriptor::inTaskWithPhysicalMask(
                kernel_task, kIODirectionInOut | kIOMemoryHostPhysicallyContiguous,
                pipe.maxBufSize, 0x00000000FFFFFFFFULL);
            if (!pipe.srcBounceMem || pipe.srcBounceMem->prepare() != kIOReturnSuccess) {
                if (pipe.srcBounceMem) { pipe.srcBounceMem->release(); pipe.srcBounceMem = nullptr; }
                return false;
            }
            IOByteCount bounceSegLen = 0;
            pipe.srcBounce = (UInt8 *)pipe.srcBounceMem->getBytesNoCopy();
            pipe.srcBouncePhys = pipe.srcBounceMem->getPhysicalSegment(0, &bounceSegLen);
            if (!pipe.srcBounce || !pipe.srcBouncePhys || bounceSegLen < pipe.maxBufSize ||
                pipe.srcBouncePhys + pipe.maxBufSize > 0x100000000ULL) {
                return false;
            }
        }

        /* Allocate Destination Ring if entries > 0 */
        if (pipe.destEntries > 0) {
            size_t ringSize = pipe.destEntries * sizeof(struct ce_desc);
            pipe.dstRingMem = IOBufferMemoryDescriptor::inTaskWithPhysicalMask(
                kernel_task,
                kIODirectionInOut | kIOMemoryHostPhysicallyContiguous,
                ringSize,
                0x00000000FFFFFFFFULL
            );
            if (!pipe.dstRingMem) {
                qca_err("Failed to allocate CE%d DST ring", i);
                return false;
            }
            if (pipe.dstRingMem->prepare() != kIOReturnSuccess) return false;
            pipe.dstRing = (struct ce_desc*)pipe.dstRingMem->getBytesNoCopy();
            IOByteCount dstSegLen = 0;
            pipe.dstRingPhys = pipe.dstRingMem->getPhysicalSegment(0, &dstSegLen);
            if (!pipe.dstRing || !pipe.dstRingPhys || dstSegLen < ringSize ||
                pipe.dstRingPhys + ringSize > 0x100000000ULL) {
                qca_err("CE%d DST ring DMA segment invalid (phys=0x%llx seg=%llu req=%zu)",
                        i, (unsigned long long)pipe.dstRingPhys,
                        (unsigned long long)dstSegLen, ringSize);
                return false;
            }
            memset(pipe.dstRing, 0, ringSize);
            char key[32];
            snprintf(key, sizeof(key), "QCACe%dDstPhys", i);
            fPci->setDiagProp(key, (u32)pipe.dstRingPhys);

            size_t buffersSize = (size_t)pipe.destEntries * pipe.maxBufSize;
            pipe.dstBufferMem = IOBufferMemoryDescriptor::inTaskWithPhysicalMask(
                kernel_task, kIODirectionInOut | kIOMemoryHostPhysicallyContiguous,
                buffersSize, 0x00000000FFFFFFFFULL);
            if (!pipe.dstBufferMem) return false;
            if (pipe.dstBufferMem->prepare() != kIOReturnSuccess) return false;
            pipe.dstBuffer = (UInt8 *)pipe.dstBufferMem->getBytesNoCopy();
            IOByteCount bufSegLen = 0;
            pipe.dstBufferPhys = pipe.dstBufferMem->getPhysicalSegment(0, &bufSegLen);
            if (!pipe.dstBuffer || !pipe.dstBufferPhys || bufSegLen < buffersSize ||
                pipe.dstBufferPhys + buffersSize > 0x100000000ULL) {
                qca_err("CE%d DST buffer DMA segment invalid (phys=0x%llx seg=%llu req=%zu)",
                        i, (unsigned long long)pipe.dstBufferPhys,
                        (unsigned long long)bufSegLen, buffersSize);
                return false;
            }
            memset(pipe.dstBuffer, 0, buffersSize);
            snprintf(key, sizeof(key), "QCACe%dBufPhys", i);
            fPci->setDiagProp(key, (u32)pipe.dstBufferPhys);
            snprintf(key, sizeof(key), "QCACe%dBufSeg", i);
            fPci->setDiagProp(key, (u32)bufSegLen);
        }


    }

    qca_info("Copy Engine pipes successfully initialized");
    return true;
}

void QCACopyEngine::startPipes()
{
    /* Mirrors ath10k_ce_init_src_ring()/ath10k_ce_init_dest_ring():
       base address, ring size, dmax, byte swap cleared, lowmark 0 and
       highmark = number of entries. The byte-swap bits live in CTRL1
       (bit 16 source, bit 17 destination) and the ring watermarks live
       in dedicated registers at CE offset 0x4c / 0x50. */
    for (unsigned i = 0; i < CE_COUNT; ++i) {
        CEPipe &pipe = fPipes[i];
        if (!pipe.srcEntries && !pipe.destEntries) continue;
        const u32 base = pipe.baseOffset;

        /* The CTRL1 read-back tells whether the copy engine really
           presented its reset value (0x80) to the host or whether the
           target cleared it while it initialized the engine. */
        const u32 ctrl1Pre = fPci->read32(base + CE_CTRL1_OFFSET);

        if (pipe.srcEntries) {
            fPci->write32(base + CE_SRC_RING_BASE_ADDR_OFFSET, (u32)pipe.srcRingPhys);
            fPci->write32(base + CE_SRC_RING_SZ_OFFSET, pipe.srcEntries);

            /* CTRL1 is read-modify-written so that the reset value
               (0x80) and any hardware-set bits survive; byte swap must
               be cleared or every descriptor gets mangled. */
            u32 ctrl = fPci->read32(base + CE_CTRL1_OFFSET);
            ctrl &= ~(CE_CTRL1_DMAX_MASK | CE_CTRL1_SRC_BYTE_SWAP | CE_CTRL1_DST_BYTE_SWAP);
            ctrl |= (pipe.maxBufSize & CE_CTRL1_DMAX_MASK);
            fPci->write32(base + CE_CTRL1_OFFSET, ctrl);

            /* Source ring watermarks: lowmark 0, highmark nentries. */
            u32 wm = fPci->read32(base + CE_SRC_WM_OFFSET);
            wm &= ~CE_WM_LOW_MASK;
            wm = (wm & ~CE_WM_HIGH_MASK) | (pipe.srcEntries & CE_WM_HIGH_MASK);
            fPci->write32(base + CE_SRC_WM_OFFSET, wm);
        }

        if (pipe.destEntries) {
            fPci->write32(base + CE_DST_RING_BASE_ADDR_OFFSET, (u32)pipe.dstRingPhys);
            fPci->write32(base + CE_DST_RING_SZ_OFFSET, pipe.destEntries);

            u32 ctrl = fPci->read32(base + CE_CTRL1_OFFSET);
            ctrl &= ~CE_CTRL1_DST_BYTE_SWAP;
            fPci->write32(base + CE_CTRL1_OFFSET, ctrl);

            /* Destination ring watermarks: lowmark 0, highmark nentries. */
            u32 wm = fPci->read32(base + CE_DST_WM_OFFSET);
            wm &= ~CE_WM_LOW_MASK;
            wm = (wm & ~CE_WM_HIGH_MASK) | (pipe.destEntries & CE_WM_HIGH_MASK);
            fPci->write32(base + CE_DST_WM_OFFSET, wm);
        }

        if (pipe.srcEntries && pipe.srcRing) {
            memset(pipe.srcRing, 0, pipe.srcEntries * sizeof(struct ce_desc));
            pipe.srcRdIdx = fPci->read32(base + CE_SRC_RD_INDEX_OFFSET) & (pipe.srcEntries - 1);
            pipe.srcWrIdx = fPci->read32(base + CE_SRC_WR_INDEX_OFFSET) & (pipe.srcEntries - 1);
        } else {
            pipe.srcRdIdx = 0;
            pipe.srcWrIdx = 0;
        }
        if (pipe.destEntries && pipe.dstRing) {
            /* Mirror ath10k_ce_init_dest_ring(): sync indices from hardware and
               leave the destination ring unposted until BMI or HTC posts buffers. */
            memset(pipe.dstRing, 0, pipe.destEntries * sizeof(struct ce_desc));
            pipe.dstRdIdx = fPci->read32(base + CE_DST_RD_INDEX_OFFSET) & (pipe.destEntries - 1);
            pipe.dstWrIdx = fPci->read32(base + CE_DST_WR_INDEX_OFFSET) & (pipe.destEntries - 1);
        } else {
            pipe.dstRdIdx = 0;
            pipe.dstWrIdx = 0;
        }
        OSSynchronizeIO();

        /* Record the programmed state so the next boot can be compared
           against the ath10k reference values. */
        fPci->setDiagProp("QCACECtrl1", fPci->read32(base + CE_CTRL1_OFFSET));
        fPci->setDiagProp("QCACECtrl1Sz", pipe.srcEntries | (pipe.destEntries << 16));
        fPci->setDiagProp("QCACESrcWm", fPci->read32(base + CE_SRC_WM_OFFSET));
        fPci->setDiagProp("QCACEDstWm", fPci->read32(base + CE_DST_WM_OFFSET));
        {
            char key[32];
            snprintf(key, sizeof(key), "QCACeCtrl1Pre%u", i);
            fPci->setDiagProp(key, ctrl1Pre);
            snprintf(key, sizeof(key), "QCACeCtrl1Post%u", i);
            fPci->setDiagProp(key, fPci->read32(base + CE_CTRL1_OFFSET));
        }
    }
}

void QCACopyEngine::haltPipes()
{
    for (unsigned i = 0; i < CE_COUNT; ++i) {
        CEPipe &pipe = fPipes[i];
        if (!pipe.srcEntries && !pipe.destEntries) continue;
        const u32 base = pipe.baseOffset;
        fPci->write32Raw(base + CE_HOST_IE_OFFSET, 0);
        fPci->write32Raw(base + CE_HOST_IS_OFFSET, CE_HOST_IS_COPY_COMPLETE_MASK);
        if (pipe.srcEntries) {
            fPci->write32Raw(base + CE_SRC_RING_SZ_OFFSET, 0);
        }
        if (pipe.destEntries) {
            fPci->write32Raw(base + CE_DST_RING_SZ_OFFSET, 0);
        }
    }
    OSSynchronizeIO();
}

void QCACopyEngine::stopPipes()
{
    for (int i = 0; i < CE_COUNT; i++) {
        CEPipe &pipe = fPipes[i];
        if (pipe.srcBounceMem) {
            pipe.srcBounceMem->complete();
            pipe.srcBounceMem->release();
            pipe.srcBounceMem = nullptr;
            pipe.srcBounce = nullptr;
            pipe.srcBouncePhys = 0;
            pipe.srcBounceBusy = false;
        }
        if (pipe.srcRingMem) {
            pipe.srcRingMem->complete();
            pipe.srcRingMem->release();
            pipe.srcRingMem = nullptr;
        }
        if (pipe.dstRingMem) {
            pipe.dstRingMem->complete();
            pipe.dstRingMem->release();
            pipe.dstRingMem = nullptr;
        }
        if (pipe.dstBufferMem) {
            pipe.dstBufferMem->complete();
            pipe.dstBufferMem->release();
            pipe.dstBufferMem = nullptr;
            pipe.dstBuffer = nullptr;
        }
    }
}

void QCACopyEngine::enableRxInterrupts()
{
    static constexpr u32 kRxPipes[] = { 1, 2 };
    for (u32 id : kRxPipes) {
        CEPipe &pipe = fPipes[id];
        if (!pipe.destEntries) continue;
        fPci->write32(pipe.baseOffset + CE_HOST_IS_OFFSET, CE_HOST_IS_COPY_COMPLETE_MASK);
        fPci->write32(pipe.baseOffset + CE_HOST_IE_OFFSET, CE_HOST_IE_COPY_COMPLETE_MASK);
    }
}

void QCACopyEngine::clearRxInterrupts()
{
    static constexpr u32 kRxPipes[] = { 1, 2 };
    for (u32 id : kRxPipes) {
        CEPipe &pipe = fPipes[id];
        if (!pipe.destEntries) continue;
        fPci->write32(pipe.baseOffset + CE_HOST_IS_OFFSET, CE_HOST_IS_COPY_COMPLETE_MASK);
    }
}

bool QCACopyEngine::hasRxPending() const
{
    static constexpr u32 kRxPipes[] = { 1, 2 };
    OSSynchronizeIO();
    for (u32 id : kRxPipes) {
        const CEPipe &pipe = fPipes[id];
        if (pipe.destEntries && pipe.dstRing &&
            le16_to_cpu(pipe.dstRing[pipe.dstRdIdx].nbytes) != 0) {
            return true;
        }
    }
    return false;
}

void QCACopyEngine::flushDiagnostics()
{
    if (fSendDiagDirty) {
        fSendDiagDirty = false;
        fPci->setDiagProp("QCACeSendOk", fLastSendWrIdx);
    }
    if (fStallDiagDirty) {
        fStallDiagDirty = false;
        fPci->setDiagProp("QCACeSendStallPipe", fLastStallPipe);
    }
}

int QCACopyEngine::send(u32 pipeId, void *buf, u32 len, bool *submitted, u16 descriptorFlags)
{
    if (submitted) *submitted = false;
    if (pipeId >= CE_COUNT || !buf || !len) return -1;
    IOLock *lock = fSendLocks[pipeId];
    if (lock) IOLockLock(lock);

    CEPipe &pipe = fPipes[pipeId];
    if (!pipe.srcEntries || !pipe.srcRing || !pipe.srcBounce || !pipe.srcBouncePhys || len > pipe.maxBufSize) {
        if (lock) IOLockUnlock(lock);
        return -1;
    }

    const u32 base = pipe.baseOffset;
    const u32 mask = pipe.srcEntries - 1;
    // A timeout after the doorbell may still leave a device-owned descriptor.
    if (pipe.srcBounceBusy) {
        const u32 read = fPci->read32(base + CE_SRC_RD_INDEX_OFFSET);
        if (read == UINT32_MAX || (read & mask) != pipe.srcWrIdx) {
            fLastStallPipe = pipeId;
            fStallDiagDirty = true;
            if (lock) IOLockUnlock(lock);
            return -1;
        }
        pipe.srcBounceBusy = false;
    }

    const u32 next = (pipe.srcWrIdx + 1) & mask;
    int fastWait = 40;
    int slowWait = 1000;
    while (next == (fPci->read32(base + CE_SRC_RD_INDEX_OFFSET) & mask)) {
        if (fastWait-- > 0) qca_udelay(5);
        else if (slowWait-- > 0) qca_mdelay(1);
        else {
            fPci->setDiagProp("QCACeSendFull", pipe.srcWrIdx);
            if (lock) IOLockUnlock(lock);
            return -1;
        }
    }

    memcpy(pipe.srcBounce, buf, len);
    struct ce_desc &desc = pipe.srcRing[pipe.srcWrIdx];
    desc.addr = cpu_to_le32((u32)pipe.srcBouncePhys);
    desc.nbytes = cpu_to_le16((u16)len);
    desc.flags = cpu_to_le16(descriptorFlags);
    OSSynchronizeIO();
    pipe.srcWrIdx = next;
    pipe.srcBounceBusy = true;
    if (submitted) *submitted = true;
    fPci->write32(base + CE_SRC_WR_INDEX_OFFSET, next);

    /* Wait for the Copy Engine to fetch the descriptor. */
    fastWait = 40;
    slowWait = 1000;
    u32 rdIdx = fPci->read32(base + CE_SRC_RD_INDEX_OFFSET);
    while (rdIdx == UINT32_MAX || (rdIdx & mask) != next) {
        if (fastWait-- > 0) qca_udelay(5);
        else if (slowWait-- > 0) qca_mdelay(1);
        else {
            fPci->setDiagProp("QCACeSendStall", rdIdx);
            fLastStallPipe = pipeId;
            fStallDiagDirty = true;
            fPci->setDiagProp("QCACeSendWr", next);
            if (lock) IOLockUnlock(lock);
            return -1;
        }
        rdIdx = fPci->read32(base + CE_SRC_RD_INDEX_OFFSET);
    }

    pipe.srcBounceBusy = false;
    fLastSendWrIdx = next;
    fSendDiagDirty = true;
    if (lock) IOLockUnlock(lock);
    return 0;
}


/* Post a descriptor on the diagnostic window's source ring without
   copying any data. The descriptor address is used verbatim, which is
   what lets the window address the target's memory space
   (ath10k_ce_send with a NULL buffer). The descriptor's metadata field
   carries the transfer id, which is 0 for the diagnostic window. */
int QCACopyEngine::diagSendRaw(u32 addr, u32 len, u32 flags)
{
    CEPipe &pipe = fPipes[CE_DIAG_PIPE];
    if (!pipe.srcEntries || !pipe.srcRing || !len || len > pipe.maxBufSize) return -1;

    const u32 base = pipe.baseOffset;
    const u32 mask = pipe.srcEntries - 1;
    const u32 next = (pipe.srcWrIdx + 1) & mask;
    int timeout = 100;
    while (next == (fPci->read32(base + CE_SRC_RD_INDEX_OFFSET) & mask) && timeout-- > 0)
        qca_mdelay(1);
    if (timeout <= 0) return -1;

    struct ce_desc &desc = pipe.srcRing[pipe.srcWrIdx];
    desc.addr = cpu_to_le32(addr);
    desc.nbytes = cpu_to_le16((u16)len);
    desc.flags = cpu_to_le16((u16)flags);
    OSSynchronizeIO();
    pipe.srcWrIdx = next;
    fPci->write32(base + CE_SRC_WR_INDEX_OFFSET, next);

    /* Wait for the Copy Engine to fetch the descriptor. ath10k detects
       the completion of a transfer the same way: the hardware advances
       the source ring's read index. */
    timeout = 100;
    u32 rdIdx = fPci->read32(base + CE_SRC_RD_INDEX_OFFSET);
    while ((rdIdx & mask) != next && timeout-- > 0) {
        qca_mdelay(1);
        rdIdx = fPci->read32(base + CE_SRC_RD_INDEX_OFFSET);
    }
    if (timeout <= 0) {
        fPci->setDiagProp("QCADiagSendStall", rdIdx);
        return -1;
    }
    return 0;
}

/* Post a destination descriptor on the diagnostic window's destination
   ring (ath10k_ce_rx_post_buf). */
int QCACopyEngine::diagPostDest(u32 addr)
{
    CEPipe &pipe = fPipes[CE_DIAG_PIPE];
    if (!pipe.destEntries || !pipe.dstRing) return -1;

    const u32 base = pipe.baseOffset;
    const u32 mask = pipe.destEntries - 1;
    const u32 next = (pipe.dstWrIdx + 1) & mask;
    int timeout = 100;
    while (next == (fPci->read32(base + CE_DST_RD_INDEX_OFFSET) & mask) && timeout-- > 0)
        qca_mdelay(1);
    if (timeout <= 0) return -1;

    struct ce_desc &desc = pipe.dstRing[pipe.dstWrIdx];
    desc.addr = cpu_to_le32(addr);
    desc.nbytes = 0;
    desc.flags = 0;
    OSSynchronizeIO();
    pipe.dstWrIdx = next;
    fPci->write32(base + CE_DST_WR_INDEX_OFFSET, pipe.dstWrIdx);
    return 0;
}

/* Wait for the diagnostic window to deliver the requested bytes. The
   completion is signalled by the destination descriptor's length field
   (ath10k_ce_completed_recv_next). */
int QCACopyEngine::diagWaitRecv(u32 len)
{
    CEPipe &pipe = fPipes[CE_DIAG_PIPE];
    if (!pipe.dstRing) return -1;

    int timeout = 100;
    struct ce_desc &desc = pipe.dstRing[pipe.dstRdIdx];
    while (le16_to_cpu(desc.nbytes) == 0 && timeout-- > 0)
        qca_mdelay(1);
    if (timeout <= 0) {
        fPci->setDiagProp("QCADiagRecvStall", pipe.dstRdIdx);
        return -1;
    }

    u16 received = le16_to_cpu(desc.nbytes);
    desc.nbytes = 0;
    desc.flags = 0;
    pipe.dstRdIdx = (pipe.dstRdIdx + 1) % pipe.destEntries;
    return received == len ? 0 : -1;
}

/* Read target memory through the diagnostic window
   (ath10k_pci_diag_read_mem).

   The window is a copy engine with a special protocol: the source
   descriptor names the *target* address to read from and the destination
   descriptor names the *host* buffer that receives the data. */
int QCACopyEngine::diagReadMem(u32 targetAddr, void *buf, u32 len)
{
    if (!buf || !len || len > DIAG_TRANSFER_LIMIT) return -1;

    /* Bounce buffer: 4-byte aligned and in DMA-able space. */
    IOBufferMemoryDescriptor *dma = IOBufferMemoryDescriptor::inTaskWithPhysicalMask(
        kernel_task, kIODirectionInOut | kIOMemoryHostPhysicallyContiguous,
        len, 0x00000000FFFFFFFFULL);
    if (!dma) return -1;
    if (dma->prepare() != kIOReturnSuccess) { dma->release(); return -1; }

    UInt8 *data = (UInt8 *)dma->getBytesNoCopy();
    dma_addr_t phys = dma->getPhysicalAddress();
    if (!data || phys > 0xffffffffULL) {
        dma->complete(); dma->release(); return -1;
    }
    memset(data, 0, len);

    u32 ceAddr = fPci->targCpuToCeAddr(targetAddr);

    int ret = diagPostDest((u32)phys);
    if (ret == 0) ret = diagSendRaw(ceAddr, len, 0);
    if (ret == 0) ret = diagWaitRecv(len);
    if (ret == 0) memcpy(buf, data, len);

    dma->complete();
    dma->release();
    return ret;
}

/* Write target memory through the diagnostic window
   (ath10k_pci_diag_write_mem).

   The roles are reversed compared to the read: the source descriptor
   names the *host* buffer that holds the data and the destination
   descriptor names the *target* address to write to. */
int QCACopyEngine::diagWriteMem(u32 targetAddr, const void *buf, u32 len)
{
    if (!buf || !len || len > DIAG_TRANSFER_LIMIT) return -1;

    IOBufferMemoryDescriptor *dma = IOBufferMemoryDescriptor::inTaskWithPhysicalMask(
        kernel_task, kIODirectionInOut | kIOMemoryHostPhysicallyContiguous,
        len, 0x00000000FFFFFFFFULL);
    if (!dma) return -1;
    if (dma->prepare() != kIOReturnSuccess) { dma->release(); return -1; }

    UInt8 *data = (UInt8 *)dma->getBytesNoCopy();
    dma_addr_t phys = dma->getPhysicalAddress();
    if (!data || phys > 0xffffffffULL) {
        dma->complete(); dma->release(); return -1;
    }
    memcpy(data, buf, len);
    OSSynchronizeIO();

    u32 ceAddr = fPci->targCpuToCeAddr(targetAddr);

    int ret = diagPostDest(ceAddr);
    if (ret == 0) ret = diagSendRaw((u32)phys, len, 0);
    if (ret == 0) ret = diagWaitRecv(len);

    dma->complete();
    dma->release();
    return ret;
}

u32 QCACopyEngine::rxPendingCount(u32 pipeId) const
{
    if (pipeId >= CE_COUNT) return 0;
    const CEPipe &pipe = fPipes[pipeId];
    if (!pipe.destEntries) return 0;
    return (pipe.dstWrIdx - pipe.dstRdIdx) & (pipe.destEntries - 1);
}

bool QCACopyEngine::rxPostBuffers(u32 pipeId, u32 count)
{
    if (pipeId >= CE_COUNT || pipeId == CE_DIAG_PIPE || count == 0) return false;
    CEPipe &pipe = fPipes[pipeId];
    if (pipe.destEntries <= 1 || !pipe.dstRing || !pipe.dstBuffer || !pipe.dstBufferPhys) {
        return false;
    }

    const u32 mask = pipe.destEntries - 1;
    const u32 maxPending = pipe.destEntries - 1;
    const u32 pending = (pipe.dstWrIdx - pipe.dstRdIdx) & mask;
    const u32 avail = (pending < maxPending) ? (maxPending - pending) : 0;
    const u32 toPost = count < avail ? count : avail;
    if (toPost == 0) return true;

    for (u32 n = 0; n < toPost; ++n) {
        const u32 write = pipe.dstWrIdx;
        struct ce_desc &desc = pipe.dstRing[write];
        desc.addr = cpu_to_le32((u32)(pipe.dstBufferPhys + (size_t)write * pipe.maxBufSize));
        desc.nbytes = 0;
        desc.flags = 0;
        pipe.dstWrIdx = (write + 1) & mask;
    }
    OSSynchronizeIO();
    fPci->write32(pipe.baseOffset + CE_DST_WR_INDEX_OFFSET, pipe.dstWrIdx);
    char key[32];
    snprintf(key, sizeof(key), "QCACe%uDstPostWr", pipeId);
    fPci->setDiagProp(key, pipe.dstWrIdx);
    return true;
}

void QCACopyEngine::dumpPipeState(const char *tag, u32 pipeId)
{
    if (!tag || pipeId >= CE_COUNT) return;
    CEPipe &pipe = fPipes[pipeId];
    const u32 base = pipe.baseOffset;
    static const struct {
        u32 offset;
        const char *name;
    } kPipeRegs[] = {
        { CE_SRC_RING_BASE_ADDR_OFFSET, "SrcBase" },
        { CE_SRC_RING_SZ_OFFSET,        "SrcSz" },
        { CE_DST_RING_BASE_ADDR_OFFSET, "DstBase" },
        { CE_DST_RING_SZ_OFFSET,        "DstSz" },
        { CE_CTRL1_OFFSET,              "Ctrl1" },
        { CE_CMD_OFFSET,                "Cmd" },
        { CE_HOST_IE_OFFSET,            "HostIe" },
        { CE_WM_STATUS_OFFSET,          "HostIs" },
        { CE_MISC_IE_OFFSET,            "MiscIe" },
        { CE_MISC_IS_OFFSET,            "MiscIs" },
        { CE_SRC_WR_INDEX_OFFSET,       "SrcWr" },
        { CE_DST_WR_INDEX_OFFSET,       "DstWr" },
        { CE_SRC_RD_INDEX_OFFSET,       "SrcRd" },
        { CE_DST_RD_INDEX_OFFSET,       "DstRd" },
        { CE_SRC_WM_OFFSET,             "SrcWm" },
        { CE_DST_WM_OFFSET,             "DstWm" },
    };
    char key[40];
    for (unsigned i = 0; i < sizeof(kPipeRegs) / sizeof(kPipeRegs[0]); ++i) {
        snprintf(key, sizeof(key), "QCA%s%s", tag, kPipeRegs[i].name);
        fPci->setDiagProp(key, fPci->read32(base + kPipeRegs[i].offset));
    }
    snprintf(key, sizeof(key), "QCA%sSwSrcRd", tag);
    fPci->setDiagProp(key, pipe.srcRdIdx);
    snprintf(key, sizeof(key), "QCA%sSwSrcWr", tag);
    fPci->setDiagProp(key, pipe.srcWrIdx);
    snprintf(key, sizeof(key), "QCA%sSwDstRd", tag);
    fPci->setDiagProp(key, pipe.dstRdIdx);
    snprintf(key, sizeof(key), "QCA%sSwDstWr", tag);
    fPci->setDiagProp(key, pipe.dstWrIdx);
    if (pipe.dstRing && pipe.dstRdIdx < pipe.destEntries) {
        OSSynchronizeIO();
        volatile const struct ce_desc *vdesc = &pipe.dstRing[pipe.dstRdIdx];
        snprintf(key, sizeof(key), "QCA%sDstDescAddr", tag);
        fPci->setDiagProp(key, le32_to_cpu(vdesc->addr));
        snprintf(key, sizeof(key), "QCA%sDstDescLen", tag);
        fPci->setDiagProp(key, le16_to_cpu(vdesc->nbytes));
        snprintf(key, sizeof(key), "QCA%sDstDescFlg", tag);
        fPci->setDiagProp(key, le16_to_cpu(vdesc->flags));
    }
}

int QCACopyEngine::recv(u32 pipeId, void *buf, u32 *len)
{
    if (pipeId >= CE_COUNT || !buf || !len || !*len) return -1;
    CEPipe &pipe = fPipes[pipeId];
    if (!pipe.destEntries || !pipe.dstRing || !pipe.dstBuffer) return -1;

    const u32 base = pipe.baseOffset;
    struct ce_desc &desc = pipe.dstRing[pipe.dstRdIdx];
    volatile const struct ce_desc *vdesc = &desc;
    OSSynchronizeIO();

    const u32 received = le16_to_cpu(vdesc->nbytes);
    if (received == 0) return -1;
    if (received > pipe.maxBufSize) return -1;
    const u32 copyLen = received < *len ? received : *len;
    UInt8 *slot = pipe.dstBuffer + (size_t)pipe.dstRdIdx * pipe.maxBufSize;
    OSSynchronizeIO();
    memcpy(buf, slot, copyLen);
    *len = received;
    desc.nbytes = 0;
    desc.flags = 0;
    pipe.dstRdIdx = (pipe.dstRdIdx + 1) % pipe.destEntries;

    /* Repost the consumed slot at the tail of the destination ring. */
    u32 write = pipe.dstWrIdx;
    struct ce_desc &tail = pipe.dstRing[write];
    tail.addr = cpu_to_le32((u32)(pipe.dstBufferPhys + (size_t)write * pipe.maxBufSize));
    tail.nbytes = 0;
    tail.flags = 0;
    OSSynchronizeIO();
    pipe.dstWrIdx = (write + 1) % pipe.destEntries;
    fPci->write32(base + CE_DST_WR_INDEX_OFFSET, pipe.dstWrIdx);
    return received <= copyLen ? 0 : -1;
}
