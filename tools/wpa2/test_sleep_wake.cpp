#include "../../kext/AirportQCA/hw/QCAPciPower.hpp"

#include <stdio.h>

static int check(bool cond, const char *name)
{
    if (!cond) {
        fprintf(stderr, "FAIL: %s\n", name);
        return 1;
    }
    return 0;
}

int main()
{
    int failures = 0;

    // 1. PCI D0 command enables BusMaster/Memory/MWI and clears I/O + INTx disable.
    const uint16_t cmd0 = QCAPciPower::computeD0Command(0x0401U);
    failures += check(cmd0 == 0x0016U, "computeD0Command clears IO+INTxDisable and sets BM+Mem+MWI");
    const uint16_t cmdPreserved = QCAPciPower::computeD0Command(0x0147U);
    failures += check(cmdPreserved == 0x0156U, "computeD0Command preserves unrelated SERR/Parity bits");

    // 2. PMCSR D0 clears power state bits [1:0] and writes 1 to PME_Status [15].
    failures += check(QCAPciPower::computeD0Pmcsr(0x8103U) == 0x8100U, "computeD0Pmcsr transitions D3->D0 and W1C PME");
    failures += check(QCAPciPower::computeD0Pmcsr(0x0000U) == 0x8000U, "computeD0Pmcsr asserts W1C even from clean D0");

    // 3. MSI restore decision.
    QCAPciPower::MsiConfig saved;
    saved.valid = true;
    saved.is64 = true;
    saved.cap = 0x50U;
    saved.ctl = 0x0081U;
    saved.addrLo = 0xFEE00000U;
    saved.data = 0x40A1U;
    failures += check(QCAPciPower::shouldRestoreMsi(saved, 0x0080U, 0xFEE00000U), "restore when MSI enable cleared");
    failures += check(QCAPciPower::shouldRestoreMsi(saved, 0x0081U, 0x00000000U), "restore when MSI addrLo zeroed");
    failures += check(!QCAPciPower::shouldRestoreMsi(saved, 0x0081U, 0xFEE00000U), "skip restore when MSI intact");
    saved.valid = false;
    failures += check(!QCAPciPower::shouldRestoreMsi(saved, 0x0080U, 0x00000000U), "skip restore without saved vector");

    // 4. Initial IOPM boot transition must not trigger wake reset.
    QCAPciPower::SleepStateTracker tracker;
    failures += check(!tracker.beginWake(), "initial state-1 ignored before any sleep");
    failures += check(tracker.wakeCount == 0, "wakeCount remains 0 on boot");

    // 5. Sleep with active Wi-Fi -> Wake restores availability.
    failures += check(tracker.beginSleep(true, true), "first sleep transitions");
    failures += check(!tracker.beginSleep(false, false), "duplicate sleep is idempotent");
    failures += check(tracker.sleepCount == 1, "sleepCount incremented once");
    failures += check(tracker.beginWake(), "wake recognized after suspend");
    bool restoreAvail = false, restoreRadio = false;
    tracker.completeWake(restoreAvail, restoreRadio);
    failures += check(restoreAvail && restoreRadio && !tracker.suspended, "wake restores radio+avail and clears suspended");

    // 6. Sleep with Wi-Fi manually turned off -> Wake keeps Wi-Fi off.
    failures += check(tracker.beginSleep(false, false), "second sleep transitions");
    failures += check(tracker.beginWake(), "second wake recognized");
    tracker.completeWake(restoreAvail, restoreRadio);
    failures += check(!restoreAvail && !restoreRadio, "wake keeps Wi-Fi off when disabled pre-sleep");

    // 7. Early interface enable() while still suspended is deferred until wake finishes.
    failures += check(tracker.beginSleep(false, false), "third sleep transitions");
    tracker.recordEnableWhileSuspended();
    failures += check(tracker.beginWake(), "third wake recognized");
    tracker.completeWake(restoreAvail, restoreRadio);
    failures += check(restoreAvail && restoreRadio, "deferred enable applied after wake");

    if (failures == 0) {
        printf("PASS: test_sleep_wake (all assertions)\n");
    }
    return failures == 0 ? 0 : 1;
}
