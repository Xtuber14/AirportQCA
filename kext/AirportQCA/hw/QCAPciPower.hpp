//
//  QCAPciPower.hpp
//  AirportQCA - Qualcomm Atheros QCA9377 Native macOS Driver
//
//  Pure PCI power/MSI config math and IOPM sleep/wake state tracking.
//

#ifndef _QCA_PCI_POWER_HPP_
#define _QCA_PCI_POWER_HPP_

#include <stdint.h>

namespace QCAPciPower {

struct MsiConfig {
    bool valid = false;
    bool is64 = false;
    uint8_t cap = 0;
    uint16_t ctl = 0;
    uint32_t addrLo = 0;
    uint32_t addrHi = 0;
    uint16_t data = 0;
};

static constexpr uint16_t kPciCmdIoSpace          = 0x0001U;
static constexpr uint16_t kPciCmdMemorySpace      = 0x0002U;
static constexpr uint16_t kPciCmdBusMaster        = 0x0004U;
static constexpr uint16_t kPciCmdMemWrInvalidate  = 0x0010U;
static constexpr uint16_t kPciCmdInterruptDisable = 0x0400U;
static constexpr uint16_t kPmcsrPowerStateMask    = 0x0003U;
static constexpr uint16_t kPmcsrPmeStatusWrite1C  = 0x8000U;
static constexpr uint16_t kMsiCtlEnableBit        = 0x0001U;
static constexpr uint16_t kMsiCtl64BitAddr        = 0x0080U;

/// Compute the PCI Command register value that enables DMA/MMIO and clears I/O and INTx disable.
inline uint16_t computeD0Command(uint16_t currentCmd)
{
    uint16_t next = currentCmd;
    next |= static_cast<uint16_t>(kPciCmdBusMaster | kPciCmdMemorySpace | kPciCmdMemWrInvalidate);
    next &= static_cast<uint16_t>(~(kPciCmdIoSpace | kPciCmdInterruptDisable));
    return next;
}

/// Compute the PMCSR value that transitions the endpoint to D0 (00) and clears PME_Status (W1C).
inline uint16_t computeD0Pmcsr(uint16_t currentPmcsr)
{
    return static_cast<uint16_t>((currentPmcsr & ~kPmcsrPowerStateMask) | kPmcsrPmeStatusWrite1C);
}

/// Return true if D3 or target reset cleared MSI enable or target address while a valid vector is saved.
inline bool shouldRestoreMsi(const MsiConfig &saved, uint16_t currentCtl, uint32_t currentAddrLo)
{
    if (!saved.cap || !saved.valid || saved.addrLo == 0) return false;
    if ((saved.ctl & kMsiCtlEnableBit) == 0) return false;
    return ((currentCtl & kMsiCtlEnableBit) == 0) || (currentAddrLo == 0);
}

/// Tracks interface radio state across IOPM sleep/wake without conflating initial boot with resume.
struct SleepStateTracker {
    bool pmInitialized = false;
    bool suspended = false;
    bool restoreRadioOnWake = false;
    bool restoreAvailOnWake = false;
    uint32_t sleepCount = 0;
    uint32_t wakeCount = 0;

    /// Transition into sleep; returns true only when transitioning from awake to suspended.
    bool beginSleep(bool radioOnNow, bool driverAvailNow)
    {
        if (suspended) return false;
        suspended = true;
        restoreRadioOnWake = radioOnNow;
        restoreAvailOnWake = driverAvailNow;
        ++sleepCount;
        return true;
    }

    /// Check whether waking from an actual suspend; initial boot state-1 returns false.
    bool beginWake()
    {
        if (!suspended) return false;
        ++wakeCount;
        return true;
    }

    void completeWake(bool &shouldRestoreAvail, bool &shouldRestoreRadio)
    {
        shouldRestoreAvail = restoreAvailOnWake;
        shouldRestoreRadio = restoreRadioOnWake;
        suspended = false;
        restoreAvailOnWake = false;
        restoreRadioOnWake = false;
    }

    void recordEnableWhileSuspended()
    {
        if (!suspended) return;
        restoreRadioOnWake = true;
        restoreAvailOnWake = true;
    }

    void recordDisableWhileSuspended()
    {
        if (!suspended) return;
        restoreRadioOnWake = false;
        restoreAvailOnWake = false;
    }
};

} // namespace QCAPciPower

#endif /* _QCA_PCI_POWER_HPP_ */
