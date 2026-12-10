//
//  AirportQCA.cpp
//  AirportQCA - Qualcomm Atheros QCA9377 Native macOS Driver
//

#include "AirportQCA.hpp"
#include "QCAPCIProvider.hpp"
#include <IOKit/network/IOOutputQueue.h>
#include <IOKit/pwr_mgt/IOPM.h>
#include <IOKit/pwr_mgt/IOPMpowerState.h>
#include "AirportQCAInterface.hpp"
#include "AirportQCAEthernetInterface.hpp"
#include "hw/QCAPCIDevice.hpp"
#include "hw/QCARsn.hpp"
#include "hw/QCAScanChannels.hpp"
#include "WCL/WCL.hpp"

#define super IO80211Controller
OSDefineMetaClassAndStructors(AirportQCA, IO80211Controller)

#define kWatchDogPeriodMs 250

static IOPMPowerState sQCAPowerStates[kQCAPowerStateCount] = {
    { kIOPMPowerStateVersion1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 },
    { kIOPMPowerStateVersion1, kIOPMPowerOn | kIOPMDeviceUsable, kIOPMPowerOn, kIOPMPowerOn, 0, 0, 0, 0, 0, 0, 0, 0 }
};

static IOReturn qcaPrepareBSDInterface(OSObject *owner, void *arg0, void *, void *, void *)
{
    AirportQCA *driver = OSDynamicCast(AirportQCA, owner);
    IO80211WorkQueue *wq = driver ? driver->getWorkQueue() : nullptr;
    if (!driver || !driver->getSkywalkInterface() || !wq || !wq->inGate() || wq->onThread()) {
        qca_err("qcaPrepareBSDInterface rejected: driver=%p wq=%p inGate=%d onThread=%d",
                driver, wq, wq ? wq->inGate() : 0, wq ? wq->onThread() : 0);
        return kIOReturnNotReady;
    }
    return driver->getSkywalkInterface()->prepareBSDInterface((ifnet_t)arg0, 0);
}

static void qcaSetStartStage(IORegistryEntry *entry, const char *stage)
{
    /* Start-stage breadcrumb on the persistent provider node: driver
       IOLog output only reaches the boot console, never the unified
       log, so after a failed boot the last QCAStartStage visible in
       ioreg marks the exact step that failed. */
    if (entry) {
        entry->setProperty("QCAStartStage", stage);
    }
}

bool AirportQCA::init(OSDictionary *properties)
{
    if (!super::init(properties)) {
        return false;
    }

    fPciNub = nullptr;
    fNetIf = nullptr;
    fBSDInterface = nullptr;
    fWorkLoop = nullptr;
    fWorkQueue = nullptr;
    fCommandGate = nullptr;
    fInterruptSource = nullptr;
    fWatchdogTimer = nullptr;
    fHalDevice = nullptr;

    fPowerState = kQCAPowerStateOff;
    fCurrentLinkStatus = 0;
    fInSetLinkStatus = false;
    fLinkActive = false;
    fDriverAvailable = false;
    fScanPending = false;
    memcpy(fCountryCode, "US", 3);
    fDiagScanReqCount = 0;
    fDiagBeaconPostCount = 0;
    fDiagScanDoneCount = 0;
    fChannel = 1;
    fRssi = -50;
    fNoise = -95;
    memset(fConnectedBssid, 0, sizeof(fConnectedBssid));
    memset(fConnectedSsid, 0, sizeof(fConnectedSsid));
    fConnectedSsidLen = 0;
    memset(fAssocRsnIE, 0, sizeof(fAssocRsnIE));
    fAssocRsnIELen = 0;
    fAuthLower = APPLE80211_AUTHTYPE_OPEN;
    fAuthUpper = APPLE80211_AUTHTYPE_NONE;
    memset(fTxPackets, 0, sizeof(fTxPackets));
    memset(fRxPackets, 0, sizeof(fRxPackets));

#ifdef IO80211FAMILY_V2
    fDriverLogPipe = nullptr;
    fDriverDataPathPipe = nullptr;
    fDriverSnapshotsPipe = nullptr;
    fDriverLogger = nullptr;
    fDriverFaultStream = nullptr;
    fDriverCoreFaultReporter = nullptr;
    fDriverFaultReporter = nullptr;
#endif

    /* Default fallback MAC address (overridden by hardware BDF / OTP during boot) */
    fMacAddress.bytes[0] = 0x00;
    fMacAddress.bytes[1] = 0x03;
    fMacAddress.bytes[2] = 0x7F;
    fMacAddress.bytes[3] = 0x11;
    fMacAddress.bytes[4] = 0x22;
    fMacAddress.bytes[5] = 0x33;

    qca_info("AirportQCA initializing");
    return true;
}

void AirportQCA::free()
{
#ifdef IO80211FAMILY_V2
    releaseCCLogs();
#endif
    if (fHalDevice) {
        delete static_cast<QCAPCIDevice*>(fHalDevice);
        fHalDevice = nullptr;
    }
    if (fWorkLoop) {
        fWorkLoop->release();
        fWorkLoop = nullptr;
    }
    if (fWorkQueue) {
        fWorkQueue->release();
        fWorkQueue = nullptr;
    }
    super::free();
}

IOService* AirportQCA::probe(IOService *provider, SInt32 *score)
{
    if (!super::probe(provider, score)) {
        return nullptr;
    }

    QCAPCIProvider *pciProvider = OSDynamicCast(QCAPCIProvider, provider);
    if (!pciProvider || !pciProvider->pciNub) {
        return nullptr;
    }

    UInt16 vendorId = pciProvider->pciNub->configRead16(kIOPCIConfigVendorID);
    UInt16 deviceId = pciProvider->pciNub->configRead16(kIOPCIConfigDeviceID);

    if (vendorId == QCA9377_PCI_VENDOR_ID && deviceId == QCA9377_1_0_DEVICE_ID) {
        qca_info("probe: matched Qualcomm Atheros QCA9377 (%04x:%04x)", vendorId, deviceId);
        pciProvider->setProperty("QCAStartStage", "controller-matched");
        *score += 2000;
        return this;
    }

    return nullptr;
}

bool AirportQCA::createWorkLoop()
{
    if (!fWorkLoop) {
        if (fWorkQueue) {
            /* Alias the shared WCL work queue as the controller work loop;
               the extra retain keeps stop()/free()'s two releases balanced. */
            fWorkQueue->retain();
            fWorkLoop = fWorkQueue;
        } else {
            fWorkLoop = IOWorkLoop::workLoop();
        }
    }
    return (fWorkLoop != nullptr);
}

#ifdef IO80211FAMILY_V2
bool AirportQCA::createWorkQueue()
{
    /* The QCAPCIProvider creates the shared IO80211WorkQueue at its early
       start and AirportQCA::start shares it; only create one here if the
       provider's queue was not available, so the single release in
       stop()/free() stays balanced. It must never replace fWorkLoop
       directly — createWorkLoop() aliases it with a retain. */
    if (!fWorkQueue) {
        fWorkQueue = IO80211WorkQueue::workQueue();
    }
    return (fWorkQueue != nullptr);
}

IO80211WorkQueue* AirportQCA::getWorkQueue() const
{
    return fWorkQueue;
}
#endif

IOWorkLoop* AirportQCA::getWorkLoop() const
{
    return fWorkLoop;
}

bool AirportQCA::start(IOService *provider)
{
    /* The controller personality is gated on IOResourceMatch=IOBSD and
       matches the QCAPCIProvider instance, the way AirportItlwm matches
       its IOPCIEDeviceWrapper. The provider owns the PCI nub and the
       IO80211WorkQueue created at its early start. */
    QCAPCIProvider *pciProvider = OSDynamicCast(QCAPCIProvider, provider);
    if (!pciProvider || !pciProvider->pciNub) {
        qca_err("start: provider is not a QCAPCIProvider with a PCI nub");
        return false;
    }
    fPciNub = pciProvider->pciNub;
    qcaSetStartStage(pciProvider, "start-entered");

#ifdef IO80211FAMILY_V2
    /* Share the provider's IO80211WorkQueue: it becomes the controller
       work loop and runs the WCL fault reporter. Each pointer carries
       exactly one retain (share + alias), released once in stop()/free(). */
    if (!fWorkQueue && pciProvider->workQueue) {
        fWorkQueue = pciProvider->workQueue;
        fWorkQueue->retain();
    }
    if (!createWorkLoop()) {
        qca_err("Failed to create workloop");
        return false;
    }

    qcaSetStartStage(pciProvider, "wcl-init");
    /* Full WCL init runs at this late stage — the IOResourceMatch=IOBSD
       gate means the WCL/Skywalk environment exists here, the same stage
       AirportItlwm runs its initCCLogs(). The parent's createIOReporters
       consumes getLogger()/getLogPipes() during IO80211Controller::start,
       so everything must be ready before super::start. */
    if (!initCCLogs()) {
        releaseCCLogs();
        return false;
    }
#endif

#ifdef AIRPORT_WCL
    UInt8 builtIn = 0;
    OSData *builtInData = OSData::withBytes(&builtIn, sizeof(builtIn));
    if (builtInData) {
        setProperty("built-in", builtInData);
        builtInData->release();
    }
    setProperty("DriverKitDriver", kOSBooleanFalse);
#endif

    qcaSetStartStage(pciProvider, "super-start");
    if (!super::start(provider)) {
#ifdef IO80211FAMILY_V2
        releaseCCLogs();
#endif
        return false;
    }

    /* Enable Bus Master, Memory, and IO decoding */
    fPciNub->setBusMasterEnable(true);
    fPciNub->setMemoryEnable(true);
    fPciNub->setIOEnable(true);
    fPciNub->configWrite8(0x41, 0);

    /* Bring the device out of any low-power state before touching the
       hardware and register device power management now — the same
       sequence AirportItlwm runs before its HAL attach. Failures are
       logged but non-fatal so the stage breadcrumb still records how
       far the hardware bring-up gets. */
    qcaSetStartStage(pciProvider, "power-domain");
    IOPowerConnection *powerParent = (IOPowerConnection *) getParentEntry(gIOPowerPlane);
    if (powerParent && fPciNub->requestPowerDomainState(
            kIOPMPowerOn, powerParent, IOPMLowestState) != IOPMNoErr) {
        qca_err("requestPowerDomainState failed");
    }
    qcaSetStartStage(pciProvider, "pm");
    initPCIPowerManagement(fPciNub);

    qcaSetStartStage(pciProvider, "command-gate");
    fCommandGate = IOCommandGate::commandGate(this);
    if (!fCommandGate) {
        qca_err("Failed to create command gate");
        stop(provider);
        return false;
    }
    fWorkLoop->addEventSource(fCommandGate);

    qcaSetStartStage(pciProvider, "mediums");
    const IONetworkMedium *primaryMedium = nullptr;
    if (!createMediumTables(&primaryMedium) ||
        !setCurrentMedium(primaryMedium) ||
        !setSelectedMedium(primaryMedium)) {
        qca_err("Failed to setup network mediums");
        stop(provider);
        return false;
    }

    /* Attach hardware interrupt source (prefer MSI if advertised, else INTx)
       BEFORE hal->init() so IOPCIFamily programs MSI capability 0x50 before
       any target reset/bootloader handshake. */
    int msiIntrIndex = -1;
    int legacyIntrIndex = -1;
    for (int index = 0; ; index++) {
        int interruptType = 0;
        if (fPciNub->getInterruptType(index, &interruptType) != kIOReturnSuccess)
            break;
        if (interruptType & kIOInterruptTypePCIMessaged) {
            msiIntrIndex = index;
            break;
        }
        if (legacyIntrIndex < 0) legacyIntrIndex = index;
    }
    int intrIndex = (msiIntrIndex >= 0) ? msiIntrIndex : legacyIntrIndex;
    if (intrIndex >= 0) {
        fInterruptSource = IOFilterInterruptEventSource::filterInterruptEventSource(
            this,
            &AirportQCA::interruptAction,
            &AirportQCA::interruptFilter,
            fPciNub,
            intrIndex);
        if (fInterruptSource && fWorkLoop->addEventSource(fInterruptSource) == kIOReturnSuccess) {
            fInterruptSource->enable();
            fPciNub->setProperty("QCAIrqMode", (msiIntrIndex >= 0) ? "msi" : "intx");
            fPciNub->setProperty("QCAIrqIndex", (UInt64)intrIndex, 32);
        } else {
            OSSafeReleaseNULL(fInterruptSource);
            fPciNub->setProperty("QCAIrqMode", "irq-setup-failed");
        }
    } else {
        fPciNub->setProperty("QCAIrqMode", "none");
    }

    qcaSetStartStage(pciProvider, "hal-init");
    /* Initialize hardware layer */
    auto *hal = new QCAPCIDevice();
    fHalDevice = hal;
    if (!hal || !hal->init(fPciNub, this)) {
        qca_err("Failed to initialize QCAPCIDevice HAL");
        fHalDevice = nullptr;
        if (hal) delete hal;
        stop(provider);
        return false;
    }
    qcaSetStartStage(pciProvider, "hal-done");

    /* Keep the valid fallback until the HAL can read a provisioned address. */
    uint8_t hardwareAddress[sizeof(fMacAddress.bytes)] = {};
    hal->getMacAddress(hardwareAddress);
    uint8_t macBits = 0;
    for (unsigned i = 0; i < sizeof(hardwareAddress); ++i) macBits |= hardwareAddress[i];
    if (macBits && !(hardwareAddress[0] & 1))
        memcpy(fMacAddress.bytes, hardwareAddress, sizeof(hardwareAddress));

    qcaSetStartStage(pciProvider, "netif-init");
    /* Register the Tahoe Skywalk protocol and its BSD-facing Ethernet interface. */
    fNetIf = new AirportQCAInterface;
    if (!fNetIf || !fNetIf->initWithController(this)) {
        qca_err("Failed to initialize Tahoe infrastructure interface");
        OSSafeReleaseNULL(fNetIf);
        stop(provider);
        return false;
    }
    fNetIf->setInterfaceRole(1);
    fNetIf->setInterfaceId(1);
    if (!fNetIf->attach(this) || !attachInterface(fNetIf, this) ||
        !IONetworkController::attachInterface((IONetworkInterface **)&fBSDInterface, false)) {
        qca_err("Failed to attach Tahoe Skywalk/BSD interfaces");
        stop(provider);
        return false;
    }
    IOSkywalkEthernetInterface::RegistrationInfo registrationInfo = {};
    if (!fNetIf->initRegistrationInfo(&registrationInfo, 1, sizeof(registrationInfo))) {
        qca_err("Failed to initialize Tahoe Skywalk registration info");
        stop(provider);
        return false;
    }
    fNetIf->mExpansionData->fRegistrationInfo =
        (IOSkywalkNetworkInterface::RegistrationInfo *)IOMalloc(sizeof(IOSkywalkNetworkInterface::RegistrationInfo));
    fNetIf->mExpansionData2->fRegistrationInfo =
        (IOSkywalkEthernetInterface::RegistrationInfo *)IOMalloc(sizeof(IOSkywalkEthernetInterface::RegistrationInfo));
    if (!fNetIf->mExpansionData->fRegistrationInfo || !fNetIf->mExpansionData2->fRegistrationInfo) {
        qca_err("Failed to allocate Tahoe Skywalk registration info");
        stop(provider);
        return false;
    }
    memcpy(fNetIf->mExpansionData->fRegistrationInfo, &registrationInfo, sizeof(registrationInfo));
    memcpy(fNetIf->mExpansionData2->fRegistrationInfo, &registrationInfo, sizeof(registrationInfo));
    fNetIf->deferBSDAttach(true);
    qcaSetStartStage(pciProvider, "netif-start");
    if (!fNetIf->start(this)) {
        qca_err("Failed to start Tahoe Skywalk interface");
        stop(provider);
        return false;
    }

    qcaSetStartStage(pciProvider, "watchdog");
    /* Setup Watchdog Timer */
    fWatchdogTimer = IOTimerEventSource::timerEventSource(
        this,
        OSMemberFunctionCast(IOTimerEventSource::Action, this, &AirportQCA::watchdogAction)
    );
    if (fWatchdogTimer) {
        fWorkLoop->addEventSource(fWatchdogTimer);
        fWatchdogTimer->setTimeoutMS(kWatchDogPeriodMs);
    }

    setLinkStatus(kIONetworkLinkValid);
    fHardwareReady = true;
    registerService();
    if (fBSDInterface) fBSDInterface->registerService();
    qcaSetStartStage(pciProvider, "registered");

    qca_info("AirportQCA started successfully with native AirPort interface");
    return true;
}

void AirportQCA::stop(IOService *provider)
{
    fHardwareReady = false;
#ifdef IO80211FAMILY_V2
    if (fDriverAvailable && fNetIf) {
        postDriverAvailability(false);
    }
#endif
    if (fSleepState.pmInitialized) {
        PMstop();
        fSleepState.pmInitialized = false;
    }
    if (fWatchdogTimer) {
        fWatchdogTimer->cancelTimeout();
        if (fWorkLoop) fWorkLoop->removeEventSource(fWatchdogTimer);
        fWatchdogTimer->release();
        fWatchdogTimer = nullptr;
    }

    if (fCommandGate) {
        if (fWorkLoop) fWorkLoop->removeEventSource(fCommandGate);
        fCommandGate->release();
        fCommandGate = nullptr;
    }

    if (fInterruptSource) {
        fInterruptSource->disable();
        if (fWorkLoop) fWorkLoop->removeEventSource(fInterruptSource);
        fInterruptSource->release();
        fInterruptSource = nullptr;
    }

    if (fBSDInterface) {
        IONetworkController::detachInterface(fBSDInterface, true);
        fBSDInterface->release();
        fBSDInterface = nullptr;
    }
    if (fNetIf) {
        fNetIf->stop(this);
        if (fNetIf->mExpansionData && fNetIf->mExpansionData->fRegistrationInfo) {
            IOFree(fNetIf->mExpansionData->fRegistrationInfo, sizeof(IOSkywalkNetworkInterface::RegistrationInfo));
            fNetIf->mExpansionData->fRegistrationInfo = nullptr;
        }
        if (fNetIf->mExpansionData2 && fNetIf->mExpansionData2->fRegistrationInfo) {
            IOFree(fNetIf->mExpansionData2->fRegistrationInfo, sizeof(IOSkywalkEthernetInterface::RegistrationInfo));
            fNetIf->mExpansionData2->fRegistrationInfo = nullptr;
        }
        detachInterface(fNetIf, true);
        fNetIf->release();
        fNetIf = nullptr;
    }

    if (fHalDevice) {
        auto *hal = static_cast<QCAPCIDevice*>(fHalDevice);
        hal->stop();
        delete hal;
        fHalDevice = nullptr;
    }

#ifdef IO80211FAMILY_V2
    releaseCCLogs();
#endif

    /* Each pointer carries one retain: fWorkLoop aliases the shared queue
       (retain in createWorkLoop) and fWorkQueue is the shared queue
       (retain in start). Release both. */
    if (fWorkLoop) {
        fWorkLoop->release();
        fWorkLoop = nullptr;
    }
    if (fWorkQueue) {
        fWorkQueue->release();
        fWorkQueue = nullptr;
    }

    super::stop(provider);
}

IONetworkInterface* AirportQCA::createInterface()
{
    AirportQCAEthernetInterface *netif = new AirportQCAEthernetInterface;
    if (!netif || !netif->initWithSkywalkInterface(this, fNetIf)) {
        OSSafeReleaseNULL(netif);
        return nullptr;
    }
    fBSDInterface = netif;
    return netif;
}

bool AirportQCA::configureInterface(IONetworkInterface *netif)
{
    if (!super::configureInterface(netif)) {
        return false;
    }
    return true;
}

IOReturn AirportQCA::enable(IONetworkInterface *netif)
{
    qca_info("enable adapter interface");
    fPowerState = kQCAPowerStateOn;
    if (fSleepState.suspended) {
        fSleepState.recordEnableWhileSuspended();
        return kIOReturnSuccess;
    }
    if (fHalDevice) {
        static_cast<QCAPCIDevice*>(fHalDevice)->start();
    }
    /* Device enable only means firmware is running. The link must stay down
     * until the station association path confirms a peer is actually joined. */
    setLinkStatus(kIONetworkLinkValid);
    fLinkActive = false;
#ifdef IO80211FAMILY_V2
    if (!fDriverAvailable) {
        postDriverAvailability(true);
    }
#endif
    return kIOReturnSuccess;
}

IOReturn AirportQCA::disable(IONetworkInterface *netif)
{
    qca_info("disable adapter interface");
    fPowerState = kQCAPowerStateOff;
    fScanPending = false;
    if (fSleepState.suspended) {
        fSleepState.recordDisableWhileSuspended();
        setLinkStatus(kIONetworkLinkValid);
        fLinkActive = false;
        return kIOReturnSuccess;
    }
    abortScan();
#ifdef IO80211FAMILY_V2
    if (fDriverAvailable) {
        postDriverAvailability(false);
    }
#endif
    if (fHalDevice) {
        static_cast<QCAPCIDevice*>(fHalDevice)->stop();
    }
    setLinkStatus(kIONetworkLinkValid);
    fLinkActive = false;
    return kIOReturnSuccess;
}

IOReturn AirportQCA::getHardwareAddress(IOEthernetAddress *addrP)
{
    if (!addrP) return kIOReturnBadArgument;
    memcpy(addrP->bytes, fMacAddress.bytes, sizeof(fMacAddress.bytes));
    return kIOReturnSuccess;
}

#ifdef IO80211FAMILY_V2
IOReturn AirportQCA::setHardwareAddress(const void *addr, UInt32 addrBytes)
{
    if (!addr || addrBytes != sizeof(fMacAddress.bytes)) return kIOReturnBadArgument;
    const uint8_t *bytes = static_cast<const uint8_t *>(addr);
    uint8_t bits = 0;
    for (unsigned i = 0; i < addrBytes; ++i) bits |= bytes[i];
    if (!bits || (bytes[0] & 1)) return kIOReturnBadArgument;
    auto applyAddress = [](OSObject *owner, void *address, void *, void *, void *) -> IOReturn {
        auto *self = static_cast<AirportQCA *>(owner);
        memcpy(self->fMacAddress.bytes, address, sizeof(self->fMacAddress.bytes));
        if (self->fBSDInterface) {
            self->fBSDInterface->setProperty(kIOMACAddress, self->fMacAddress.bytes,
                                             sizeof(self->fMacAddress.bytes));
            if (ifnet_t ifp = self->fBSDInterface->getIfnet()) {
                ifnet_set_lladdr(ifp, self->fMacAddress.bytes, sizeof(self->fMacAddress.bytes));
            }
        }
        return kIOReturnSuccess;
    };
#if QCA_NATIVE_JOIN_TEST
    if (fCommandGate) {
        return fCommandGate->runAction(applyAddress, const_cast<void *>(addr));
    }
#endif
    return applyAddress(this, const_cast<void *>(addr), nullptr, nullptr, nullptr);
}
#endif

#ifndef IO80211FAMILY_V2
IOReturn AirportQCA::setHardwareAddress(const IOEthernetAddress *addrP)
{
    if (!addrP) return kIOReturnBadArgument;
    memcpy(fMacAddress.bytes, addrP->bytes, sizeof(fMacAddress.bytes));
    return kIOReturnSuccess;
}

#endif

UInt32 AirportQCA::outputPacket(mbuf_t m, void *param)
{
    if (!m) return 0;
    if (!fSleepState.suspended && fHalDevice && fLinkActive) {
        UInt32 result = static_cast<QCAPCIDevice*>(fHalDevice)->transmitPacket(m);
        if (result == kIOReturnOutputSuccess) {
            ++fTxPackets[0];
            return result;
        }
        freePacket(m);
        return kIOReturnOutputDropped;
    }
    freePacket(m);
    return 0;
}

#ifndef IO80211FAMILY_V2
int AirportQCA::outputRaw80211Packet(IO80211Interface *interface, mbuf_t m)
{
    if (!m) return 0;
    if (!fSleepState.suspended && fHalDevice) {
        return static_cast<QCAPCIDevice*>(fHalDevice)->transmitRaw80211(m);
    }
    freePacket(m);
    return 0;
}

bool AirportQCA::useAppleRSNSupplicant(IO80211Interface *interface)
{
    /* Delegate 802.1X / WPA2-PSK 4-way handshake to macOS native corewland */
    return true;
}
#endif

static void fillCardCapabilities(apple80211_capability_data *d)
{
    memset(d, 0, sizeof(*d));
    d->version = APPLE80211_VERSION;
    d->capabilities[0] = (1 << APPLE80211_CAP_WEP) | (1 << APPLE80211_CAP_TKIP) |
        (1 << APPLE80211_CAP_AES_CCM) | (1 << APPLE80211_CAP_IBSS) | (1 << APPLE80211_CAP_PMGT);
    d->capabilities[1] = (1 << (APPLE80211_CAP_TXPMGT - 8)) |
        (1 << (APPLE80211_CAP_SHSLOT - 8)) | (1 << (APPLE80211_CAP_SHPREAMBLE - 8)) |
        (1 << (APPLE80211_CAP_MONITOR - 8)) | (1 << (APPLE80211_CAP_TKIPMIC - 8)) |
        (1 << (APPLE80211_CAP_WPA1 - 8)) | (1 << (APPLE80211_CAP_WPA2 - 8)) |
        (1 << (APPLE80211_CAP_WPA - 8));
    d->capabilities[2] = (1 << (APPLE80211_CAP_BURST - 16)) |
        (1 << (APPLE80211_CAP_WME - 16)) | (1 << (APPLE80211_CAP_SHORT_GI_40MHZ - 16)) |
        (1 << (APPLE80211_CAP_SHORT_GI_20MHZ - 16));
#ifdef AIRPORT_WCL
    // Apple80211Scan checks capability byte 5, bit 6 before waiting for ScanDone.
    d->capabilities[5] |= 0x40;
#endif
}

SInt32 AirportQCA::dispatchApple80211Request(unsigned int request_type, int request_number,
                                             void *data, UInt32 requestedChannel)
{
    if (request_type != SIOCGA80211 && request_type != SIOCSA80211) {
        return kIOReturnError;
    }

    switch (request_number) {
        case APPLE80211_IOC_CARD_CAPABILITIES:
            if (data) fillCardCapabilities(static_cast<apple80211_capability_data *>(data));
            return kIOReturnSuccess;

        case APPLE80211_IOC_PHY_MODE: {
            if (data && request_type == SIOCGA80211) {
                auto *phy = (apple80211_phymode_data*)data;
                phy->version = APPLE80211_VERSION;
                phy->phy_mode = APPLE80211_MODE_11A | APPLE80211_MODE_11B |
                                APPLE80211_MODE_11G | APPLE80211_MODE_11N |
                                APPLE80211_MODE_11AC;
                if (fLinkActive) {
                    phy->active_phy_mode = fLinkIsVht
                        ? APPLE80211_MODE_11AC
                        : (fLinkIsHt ? APPLE80211_MODE_11N
                                     : (fChannel > 14 ? APPLE80211_MODE_11A : APPLE80211_MODE_11G));
                } else {
                    phy->active_phy_mode = APPLE80211_MODE_11AC;
                }
            }
            return kIOReturnSuccess;
        }

        case APPLE80211_IOC_STATE: {
            if (data && request_type == SIOCGA80211) {
                auto *state = (apple80211_state_data*)data;
                state->version = APPLE80211_VERSION;
                state->state = fLinkActive ? APPLE80211_S_RUN : APPLE80211_S_INIT;
            }
            return kIOReturnSuccess;
        }

        case APPLE80211_IOC_RSSI: {
            if (data && request_type == SIOCGA80211) {
                auto *rssi = (apple80211_rssi_data*)data;
                memset(rssi, 0, sizeof(*rssi));
                rssi->version = APPLE80211_VERSION;
                rssi->num_radios = 1;
                rssi->rssi_unit = APPLE80211_UNIT_DBM;
                rssi->rssi[0] = fRssi;
                rssi->aggregate_rssi = fRssi;
            }
            return kIOReturnSuccess;
        }

        case APPLE80211_IOC_NOISE: {
            if (data && request_type == SIOCGA80211) {
                auto *noise = (apple80211_noise_data*)data;
                memset(noise, 0, sizeof(*noise));
                noise->version = APPLE80211_VERSION;
                noise->num_radios = 1;
                noise->noise_unit = APPLE80211_UNIT_DBM;
                noise->noise[0] = fNoise;
                noise->aggregate_noise = fNoise;
            }
            return kIOReturnSuccess;
        }

        case APPLE80211_IOC_CHANNEL: {
            if (data) {
                auto *chan = (apple80211_channel_data*)data;
                if (request_type == SIOCGA80211) {
                    chan->version = APPLE80211_VERSION;
                    chan->channel.version = APPLE80211_VERSION;
                    chan->channel.channel = fChannel;
                    const uint32_t bwFlag = (fLinkActive && fLinkBwMHz >= 80)
                        ? APPLE80211_C_FLAG_80MHZ
                        : ((fLinkActive && fLinkBwMHz >= 40) ? APPLE80211_C_FLAG_40MHZ : APPLE80211_C_FLAG_20MHZ);
                    chan->channel.flags = bwFlag |
                        ((fChannel > 14) ? APPLE80211_C_FLAG_5GHZ : APPLE80211_C_FLAG_2GHZ);
                } else {
                    fChannel = chan->channel.channel;
                    if (!fSleepState.suspended && fHalDevice) {
                        static_cast<QCAPCIDevice*>(fHalDevice)->setChannel(fChannel);
                    }
                }
            }
            return kIOReturnSuccess;
        }

        case APPLE80211_IOC_OP_MODE: {
            if (data && request_type == SIOCGA80211) {
                auto *op = (apple80211_opmode_data*)data;
                op->version = APPLE80211_VERSION;
                op->op_mode = APPLE80211_M_STA;
            }
            return kIOReturnSuccess;
        }

        case APPLE80211_IOC_POWER: {
            if (data) {
                auto *pwr = (apple80211_power_data*)data;
                if (request_type == SIOCGA80211) {
                    pwr->version = APPLE80211_VERSION;
                    pwr->num_radios = 1;
                    pwr->power_state[0] = (fPowerState == kQCAPowerStateOn)
                                           ? APPLE80211_POWER_ON : APPLE80211_POWER_OFF;
                } else {
                    interfaceSetPower(pwr->power_state[0] != APPLE80211_POWER_OFF);
                }
            }
            return kIOReturnSuccess;
        }

        case APPLE80211_IOC_SSID: {
            if (data && request_type == SIOCGA80211) {
                auto *ssid = (apple80211_ssid_data*)data;
                memset(ssid, 0, sizeof(*ssid));
                ssid->version = APPLE80211_VERSION;
                if (fLinkActive && fConnectedSsidLen) {
                    const u32 len = fConnectedSsidLen <= sizeof(ssid->ssid_bytes)
                        ? fConnectedSsidLen : sizeof(ssid->ssid_bytes);
                    ssid->ssid_len = len;
                    memcpy(ssid->ssid_bytes, fConnectedSsid, len);
                    return kIOReturnSuccess;
                }
                return kIOReturnNotReady;
            }
            return kIOReturnSuccess;
        }

        case APPLE80211_IOC_BSSID: {
            if (data && request_type == SIOCGA80211) {
                auto *bssid = (apple80211_bssid_data*)data;
                memset(bssid, 0, sizeof(*bssid));
                bssid->version = APPLE80211_VERSION;
                if (fLinkActive) {
                    memcpy(bssid->bssid.octet, fConnectedBssid, sizeof(fConnectedBssid));
                    return kIOReturnSuccess;
                }
                return kIOReturnNotReady;
            }
            return kIOReturnSuccess;
        }

        case APPLE80211_IOC_SUPPORTED_CHANNELS: {
            if (data && request_type == SIOCGA80211) {
                auto *sc = (apple80211_sup_channel_data*)data;
                sc->version = APPLE80211_VERSION;
                sc->num_channels = 0;
                for (uint8_t channel : QCAScanChannels::kAdvertisedChannels) {
                    auto &entry = sc->supported_channels[sc->num_channels++];
                    entry.version = APPLE80211_VERSION;
                    entry.channel = channel;
                    const bool fiveGHz = QCAScanChannels::is5GHzChannel(channel);
                    const bool dfs = QCAScanChannels::isDfsChannel5G(channel);
                    entry.flags = APPLE80211_C_FLAG_20MHZ |
                        (fiveGHz ? (APPLE80211_C_FLAG_5GHZ | APPLE80211_C_FLAG_40MHZ) : APPLE80211_C_FLAG_2GHZ) |
                        ((fiveGHz && QCAScanChannels::vht80CenterChannel(channel) != 0) ? APPLE80211_C_FLAG_80MHZ : 0U) |
                        (dfs ? APPLE80211_C_FLAG_DFS : APPLE80211_C_FLAG_ACTIVE);
                }
            }
            return kIOReturnSuccess;
        }

        case APPLE80211_IOC_LOCALE: {
            if (data && request_type == SIOCGA80211) {
                auto *loc = (apple80211_locale_data*)data;
                loc->version = APPLE80211_VERSION;
                loc->locale = APPLE80211_LOCALE_FCC;
            }
            return kIOReturnSuccess;
        }

        case APPLE80211_IOC_TXPOWER: {
            if (data && request_type == SIOCGA80211) {
                auto *tp = (apple80211_txpower_data*)data;
                tp->version = APPLE80211_VERSION;
                tp->txpower_unit = APPLE80211_UNIT_DBM;
                tp->txpower = 17; /* 17 dBm typical */
            }
            return kIOReturnSuccess;
        }

        case APPLE80211_IOC_POWERSAVE: {
            if (data && request_type == SIOCGA80211) {
                auto *ps = (apple80211_powersave_data*)data;
                ps->version = APPLE80211_VERSION;
                ps->powersave_level = APPLE80211_POWERSAVE_MODE_DISABLED;
            }
            return kIOReturnSuccess;
        }

        case APPLE80211_IOC_PROTMODE: {
            if (data && request_type == SIOCGA80211) {
                auto *pm = (apple80211_protmode_data*)data;
                pm->version = APPLE80211_VERSION;
                pm->protmode = APPLE80211_PROTMODE_AUTO;
                pm->threshold = 2347;
            }
            return kIOReturnSuccess;
        }

        case APPLE80211_IOC_AUTH_TYPE: {
            if (data && request_type == SIOCGA80211) {
                auto *auth = (apple80211_authtype_data*)data;
                auth->version = APPLE80211_VERSION;
                auth->authtype_lower = fAuthLower;
                auth->authtype_upper = fAuthUpper;
            }
            return kIOReturnSuccess;
        }

        case APPLE80211_IOC_RSN_IE: {
            if (data && request_type == SIOCGA80211) {
                auto *rsn = (apple80211_rsn_ie_data*)data;
                memset(rsn, 0, sizeof(*rsn));
                rsn->version = APPLE80211_VERSION;
                if (fLinkActive && fAssocRsnIELen && fAssocRsnIELen <= sizeof(rsn->ie)) {
                    rsn->len = fAssocRsnIELen;
                    memcpy(rsn->ie, fAssocRsnIE, fAssocRsnIELen);
                    return kIOReturnSuccess;
                }
                return kIOReturnNotReady;
            }
            return kIOReturnSuccess;
        }

        case APPLE80211_IOC_RATE: {
            if (data && request_type == SIOCGA80211) {
                auto *rate = (apple80211_rate_data*)data;
                rate->version = APPLE80211_VERSION;
                rate->num_radios = 1;
                rate->rate[0] = fLinkActive ? fLinkRateMbps : 0;
            }
            return kIOReturnSuccess;
        }

        case APPLE80211_IOC_ASSOCIATE_RESULT: {
            if (data && request_type == SIOCGA80211) {
                auto *ar = (apple80211_assoc_result_data*)data;
                ar->version = APPLE80211_VERSION;
                ar->result = fLinkActive ? APPLE80211_RESULT_SUCCESS : APPLE80211_RESULT_UNAVAILABLE;
            }
            return kIOReturnSuccess;
        }

        case APPLE80211_IOC_DRIVER_VERSION: {
            if (data && request_type == SIOCGA80211) {
                auto *dv = (apple80211_version_data*)data;
                dv->version = APPLE80211_VERSION;
                dv->string_len = (u_int16_t)snprintf(dv->string, sizeof(dv->string),
                                          "AirportQCA 1.0.0 (QCA9377)");
            }
            return kIOReturnSuccess;
        }

        case APPLE80211_IOC_HARDWARE_VERSION: {
            if (data && request_type == SIOCGA80211) {
                auto *hv = (apple80211_version_data*)data;
                hv->version = APPLE80211_VERSION;
                hv->string_len = (u_int16_t)snprintf(hv->string, sizeof(hv->string),
                                          "Qualcomm Atheros QCA9377 Rev 1.0");
            }
            return kIOReturnSuccess;
        }

        case APPLE80211_IOC_MCS_INDEX_SET:
        case APPLE80211_IOC_ROAM_THRESH:
        case APPLE80211_IOC_INT_MIT: {
            return kIOReturnSuccess;
        }

        case APPLE80211_IOC_SCAN_REQ:
            return requestScan(nullptr);

        case APPLE80211_IOC_ASSOCIATE: {
            qca_info("apple80211Request: ASSOCIATE");
            if (!data || !fHalDevice) return kIOReturnNotReady;
            const auto *assoc = static_cast<const apple80211_assoc_data *>(data);
            fAuthLower = assoc->ad_auth_lower;
            fAuthUpper = assoc->ad_auth_upper;
#if QCA_NATIVE_JOIN_TEST
            return fCommandGate
                ? fCommandGate->runAction(stationJoinAction, data, &requestedChannel)
                : kIOReturnNotReady;
#elif defined(AIRPORT_WCL)
            // The native join state machine must handle authentication and
            // association before sending any station VDEV/peer operations.
            static_cast<QCAPCIDevice *>(fHalDevice)->setDiagStr("QCAJoinState", "native-association-unimplemented");
            return kIOReturnUnsupported;
#else
            return static_cast<QCAPCIDevice *>(fHalDevice)->associate(
                static_cast<apple80211_assoc_data *>(data), requestedChannel ? requestedChannel : fChannel) == 0
                ? kIOReturnSuccess : kIOReturnIOError;
#endif
        }

        case APPLE80211_IOC_DISASSOCIATE: {
            qca_info("apple80211Request: DISASSOCIATE");
            const bool wasActive = fLinkActive;
            u8 prevBssid[6] = {};
            memcpy(prevBssid, fConnectedBssid, sizeof(prevBssid));
            fLinkActive = false;
            fLinkRateMbps = 54;
            fLinkIsHt = false;
            fLinkIsVht = false;
            fLinkMaxMcs = 0;
            fLinkBwMHz = 20;
            memset(fConnectedBssid, 0, sizeof(fConnectedBssid));
            memset(fConnectedSsid, 0, sizeof(fConnectedSsid));
            fConnectedSsidLen = 0;
            fAssocRsnIELen = 0;
            memset(fAssocRsnIE, 0, sizeof(fAssocRsnIE));
            if (!fSleepState.suspended && fHalDevice) {
                static_cast<QCAPCIDevice*>(fHalDevice)->disassociate();
            }
            if (fNetIf) {
#ifdef IO80211FAMILY_V2
                fNetIf->setDataPathState(false);
#endif
                if (wasActive) {
                    fNetIf->onDisconnect(prevBssid, 3, false, kIOReturnSuccess, false);
                }
            }
            setLinkStatus(kIONetworkLinkValid);
            return kIOReturnSuccess;
        }

        case APPLE80211_IOC_CIPHER_KEY: {
            qca_info("apple80211Request: CIPHER_KEY (installing AES/TKIP key)");
            if (!fSleepState.suspended && data && fHalDevice) {
                auto *key = (apple80211_key*)data;
                static_cast<QCAPCIDevice*>(fHalDevice)->installKey(key);
            }
            return kIOReturnSuccess;
        }

        case APPLE80211_IOC_COUNTRY_CODE: {
            if (data && request_type == SIOCSA80211) {
                auto *cc = (apple80211_country_code_data*)data;
                qca_info("apple80211Request: setting country code %c%c", cc->cc[0], cc->cc[1]);
            }
            return kIOReturnSuccess;
        }

        default:
            break;
    }

    return kIOReturnSuccess;
}

#ifndef IO80211FAMILY_V2
SInt32 AirportQCA::apple80211Request(unsigned int type, int number, IO80211Interface *, void *data)
{
    return dispatchApple80211Request(type, number, data);
}
#endif


const OSString* AirportQCA::newVendorString() const
{
    return OSString::withCString("Qualcomm Atheros");
}

const OSString* AirportQCA::newModelString() const
{
    return OSString::withCString("QCA9377 802.11ac Wireless Network Adapter");
}

bool AirportQCA::createMediumTables(const IONetworkMedium **primary)
{
    OSDictionary *mediumDict = OSDictionary::withCapacity(3);
    if (!mediumDict) return false;

    IONetworkMedium *medium = IONetworkMedium::medium(kIOMediumIEEE80211Auto, 433300000ULL);
    IONetworkMedium::addMedium(mediumDict, medium);
    if (primary) *primary = medium;
    medium->release();

    bool result = publishMediumDictionary(mediumDict);
    mediumDict->release();
    return result;
}

bool AirportQCA::setLinkStatus(UInt32 status, const IONetworkMedium *activeMedium, UInt64 speed, OSData *data)
{
    if (status == fCurrentLinkStatus && !activeMedium && !speed && !data) {
        return true;
    }
    bool result = super::setLinkStatus(status, activeMedium, speed, data);
    fCurrentLinkStatus = status;
    if (!fInSetLinkStatus) {
        fInSetLinkStatus = true;
        bool active = (status & kIONetworkLinkActive) != 0;
#ifndef AIRPORT_WCL
        /* On Tahoe WCL, IO80211InfraInterface::setLinkStateInternal calls back
           into controller->setLinkStatus(); calling fNetIf->setLinkState() here
           creates infinite mutual recursion and a kernel stack double fault. */
        if (fNetIf) {
            fNetIf->setLinkState(active ? kIO80211NetworkLinkUp : kIO80211NetworkLinkDown, 0, false, 30, 0);
        }
#endif
        if (fBSDInterface) {
            fBSDInterface->setLinkState(active ? kIO80211NetworkLinkUp : kIO80211NetworkLinkDown);
        }
        fInSetLinkStatus = false;
    }
    return result;
}

bool AirportQCA::interruptFilter(OSObject *owner, IOFilterInterruptEventSource *src)
{
    AirportQCA *that = OSDynamicCast(AirportQCA, owner);
    if (!that || !that->fHalDevice) return false;
    return static_cast<QCAPCIDevice *>(that->fHalDevice)->filterInterrupt();
}

void AirportQCA::interruptAction(OSObject *owner, IOInterruptEventSource *src, int count)
{
    AirportQCA *that = OSDynamicCast(AirportQCA, owner);
    if (that) that->handleHardwareInterrupt();
}

void AirportQCA::handleHardwareInterrupt()
{
    if (fHalDevice) {
        static_cast<QCAPCIDevice *>(fHalDevice)->handleInterrupt();
    }
}

void AirportQCA::watchdogAction(IOTimerEventSource *timer)
{
    if (fSleepState.suspended) return;
    if (fHalDevice) {
        static_cast<QCAPCIDevice*>(fHalDevice)->watchdogCheck();
    }
    if (!fSleepState.suspended && fWatchdogTimer) {
        fWatchdogTimer->setTimeoutMS(kWatchDogPeriodMs);
    }
}

IOReturn AirportQCA::requestScan(const u8 *channels)
{
    return fCommandGate
        ? fCommandGate->runAction(scanAction, const_cast<u8 *>(channels))
        : kIOReturnNotReady;
}

IOReturn AirportQCA::abortScan()
{
    bool abort = true;
    return fCommandGate
        ? fCommandGate->runAction(scanAction, nullptr, &abort)
        : kIOReturnNotReady;
}

IOReturn AirportQCA::scanAction(OSObject *owner, void *channels, void *abort, void *, void *)
{
    auto *self = static_cast<AirportQCA *>(owner);
    auto *hal = static_cast<QCAPCIDevice *>(self->fHalDevice);
    if (abort) {
        if (!self->fScanPending) return kIOReturnSuccess;
        if (self->fSleepState.suspended || !hal) {
            self->notifyScanComplete(kIOReturnAborted);
            return kIOReturnSuccess;
        }
        return hal->abortScan();
    }
    if (self->fSleepState.suspended || !hal) return kIOReturnNotReady;
    if (self->fScanPending) return kIOReturnBusy;
    hal->setDiagProp("QCAScanReqCount", ++self->fDiagScanReqCount);
    const IOReturn result = hal->startScan(static_cast<const u8 *>(channels));
    self->fScanPending = result == kIOReturnSuccess;
    return result;
}

#if QCA_NATIVE_JOIN_TEST
IOReturn AirportQCA::stationJoinAction(OSObject *owner, void *request, void *channel, void *, void *)
{
    auto *self = static_cast<AirportQCA *>(owner);
    auto *hal = static_cast<QCAPCIDevice *>(self->fHalDevice);
    if (self->fSleepState.suspended || !hal) {
        if (!request && self->fNetIf) {
            return self->postMessage(self->fNetIf, AirportWCL::JoinAbortComplete, nullptr, 0, true);
        }
        return kIOReturnNotReady;
    }
    if (request && channel) {
        return hal->beginStationJoin(*static_cast<const apple80211_assoc_data *>(request),
                                     *static_cast<const UInt32 *>(channel), self->fMacAddress.bytes);
    }
    const IOReturn status = hal->abortStationJoin();
    if (status == kIOReturnNotFound && self->fNetIf)
        return self->postMessage(self->fNetIf, AirportWCL::JoinAbortComplete, nullptr, 0, true);
    return status;
}

IOReturn AirportQCA::abortStationJoin()
{
    return fCommandGate ? fCommandGate->runAction(stationJoinAction) : kIOReturnNotReady;
}

void AirportQCA::notifyStationAssociated(const u8 *bssid, const u8 *rsnIE, u16 rsnLen)
{
    fAssocRsnIELen = 0;
    memset(fAssocRsnIE, 0, sizeof(fAssocRsnIE));
    if (rsnIE && rsnLen && rsnLen <= sizeof(fAssocRsnIE)) {
        fAssocRsnIELen = rsnLen;
        memcpy(fAssocRsnIE, rsnIE, rsnLen);
    }
    if (fNetIf && bssid) {
        fNetIf->onAssocComplete(bssid, kIOReturnSuccess, 0);
    }
}

void AirportQCA::notifyStationConnected(const u8 *bssid, const u8 *ssid, u32 ssidLength, u32 channel,
                                        u32 linkRateMbps, bool isHt, bool isVht, u8 maxMcs, u8 bwMHz)
{
    if (!bssid || !ssid || !ssidLength || ssidLength > sizeof(fConnectedSsid)) return;
    memcpy(fConnectedBssid, bssid, sizeof(fConnectedBssid));
    memcpy(fConnectedSsid, ssid, ssidLength);
    fConnectedSsidLen = ssidLength;
    fChannel = channel;
    fLinkRateMbps = linkRateMbps ? linkRateMbps : 54;
    fLinkIsHt = isHt;
    fLinkIsVht = isVht;
    fLinkMaxMcs = maxMcs;
    fLinkBwMHz = bwMHz ? bwMHz : 20;
    fLinkActive = true;

    if (fNetIf) {
        fNetIf->setCurrentApAddress(reinterpret_cast<ether_addr *>(fConnectedBssid));
        fNetIf->onConnectComplete(bssid, ssid, ssidLength, channel, fRssi);
        fNetIf->setDataPathState(true);
    }
    setLinkStatus(kIONetworkLinkValid | kIONetworkLinkActive, getSelectedMedium(),
                  static_cast<UInt64>(fLinkRateMbps) * 1000000ULL);
    if (fHalDevice) {
        static_cast<QCAPCIDevice *>(fHalDevice)->setDiagProp("QCAJoinResultPostStatus", 0);
    }
}

void AirportQCA::notifyStationDisconnected(const u8 *bssid, u16 reason, bool unexpected)
{
    const bool wasActive = fLinkActive;
    fLinkActive = false;
    fLinkRateMbps = 54;
    fLinkIsHt = false;
    fLinkIsVht = false;
    fLinkMaxMcs = 0;
    fLinkBwMHz = 20;
    memset(fConnectedBssid, 0, sizeof(fConnectedBssid));
    memset(fConnectedSsid, 0, sizeof(fConnectedSsid));
    fConnectedSsidLen = 0;
    fAssocRsnIELen = 0;
    memset(fAssocRsnIE, 0, sizeof(fAssocRsnIE));
    if (fNetIf) {
        fNetIf->setDataPathState(false);
        if (wasActive || unexpected) {
            fNetIf->onDisconnect(bssid, reason, unexpected, kIOReturnOffline, false);
        }
    }
    setLinkStatus(kIONetworkLinkValid);
}

void AirportQCA::notifyStationJoinResult(IOReturn status, const u8 *bssid, bool aborted)
{
    if (!fNetIf) return;
    auto *hal = static_cast<QCAPCIDevice *>(fHalDevice);
    if (status != kIOReturnSuccess && fLinkActive) {
        notifyStationDisconnected(bssid, 3, false);
        return;
    }
    const IOReturn posted = fNetIf->onDisconnect(bssid, 0, false, status, aborted);
    if (hal) hal->setDiagProp("QCAJoinResultPostStatus", static_cast<u32>(posted));
}

void AirportQCA::deliverRxPacket(const uint8_t *ethFrame, size_t ethLength)
{
    if (!fLinkActive || !fBSDInterface || !ethFrame || ethLength < 14 || ethLength > 1600)
        return;
    mbuf_t m = allocatePacket(static_cast<UInt32>(ethLength));
    if (!m) return;
    if (mbuf_len(m) >= ethLength && !mbuf_next(m)) {
        memcpy(mbuf_data(m), ethFrame, ethLength);
    } else if (mbuf_copyback(m, 0, ethLength, ethFrame, MBUF_DONTWAIT) != 0) {
        freePacket(m);
        return;
    }
    ++fRxPackets[0];
    fBSDInterface->inputPacket(m, static_cast<UInt32>(ethLength));
}

IOReturn AirportQCA::copyExtendedBssInfo(void *data, size_t capacity)
{
    if (!data || capacity < 0x214) return kIOReturnBadArgument;
    if (!fLinkActive) return kIOReturnNotReady;
    bzero(data, 0x214);
    auto *bytes = static_cast<uint8_t *>(data);

    apple80211_rate_set_data rates = {};
    rates.version = APPLE80211_VERSION;
    static constexpr uint8_t kRates[] = {1, 2, 5, 11, 6, 9, 12, 18, 24, 36, 48, 54};
    const size_t rateOffset = (fChannel > 14) ? 4U : 0U;
    rates.num_rates = static_cast<u16>(sizeof(kRates) - rateOffset);
    for (u16 i = 0; i < rates.num_rates; ++i) {
        rates.rates[i].version = APPLE80211_VERSION;
        rates.rates[i].rate = kRates[rateOffset + i];
    }
    memcpy(bytes, &rates, sizeof(rates));

    apple80211_mcs_index_set_data mcs = {};
    mcs.version = APPLE80211_VERSION;
    if (fLinkIsHt) {
        mcs.mcs_set_map[0] = 0xff;
    }
    memcpy(bytes + 0xbc, &mcs, sizeof(mcs));

    apple80211_vht_mcs_index_set_data vht = {};
    vht.version = APPLE80211_VERSION;
    vht.mcs_map = fLinkIsVht ? 0xfffe : 0xffff;
    memcpy(bytes + 0xcc, &vht, sizeof(vht));

    uint32_t heVersion = APPLE80211_VERSION;
    uint16_t heMap = 0xffff;
    memcpy(bytes + 0xd4, &heVersion, sizeof(heVersion));
    memcpy(bytes + 0xd8, &heMap, sizeof(heMap));

    if (fAssocRsnIELen && fAssocRsnIELen <= 0x214 - 0x113) {
        memcpy(bytes + 0x113, fAssocRsnIE, fAssocRsnIELen);
    }
    return kIOReturnSuccess;
}
#endif

void AirportQCA::notifyScanComplete(IOReturn status)
{
    const bool wasPending = fScanPending;
    fScanPending = false;
    if (!fNetIf || !wasPending) return;
    auto *hal = static_cast<QCAPCIDevice *>(fHalDevice);
    if (hal) hal->setDiagProp("QCAScanDoneCount", ++fDiagScanDoneCount);
#ifdef AIRPORT_WCL
    const IOReturn posted = postMessage(fNetIf, AirportWCL::ScanDone, &status, sizeof(status), true);
    if (hal) {
        hal->setDiagProp("QCAScanDoneStatus", static_cast<u32>(status));
        hal->setDiagProp("QCAScanDonePostStatus", static_cast<u32>(posted));
    }
#else
    fNetIf->postMessage(APPLE80211_M_SCAN_DONE, nullptr, 0, false);
#endif
}

void AirportQCA::reportScanBeacon(const u8 *frame, u32 frameLength, u32 channel, u32 snr)
{
    static const u32 kBeaconHeaderLength = 24 + 12;
    if (channel >= 2412 && channel <= 2472) {
        channel = (channel - 2407) / 5;
    } else if (channel == 2484) {
        channel = 14;
    } else if (channel >= 5000 && channel <= 5900) {
        channel = (channel - 5000) / 5;
    }
    if (!fNetIf || !frame || frameLength < kBeaconHeaderLength ||
        frameLength > 2048 || channel < 1 || channel > 196 ||
        (channel > 14 && channel < 36))
        return;

    const u16 frameControl = (u16)((u16)frame[0] | ((u16)frame[1] << 8));
    const u16 subtype = frameControl & 0x00f0;
    if ((frameControl & 0x000c) != 0 || (subtype != 0x0080 && subtype != 0x0050))
        return;

    const u8 *bssid = frame + 16;
    if ((bssid[0] & 1) != 0) return;
    const u8 *ies = frame + kBeaconHeaderLength;
    const u32 ieLength = frameLength - kBeaconHeaderLength;
    if (!AirportWCL::validIEs(ies, ieLength)) return;
    if (const u32 elemChannel = QCARsn::extractBeaconChannel(ies, ieLength, channel)) {
        channel = elemChannel;
    }

    AirportWCL::BeaconMetadata *metadata = static_cast<AirportWCL::BeaconMetadata *>(
        IOMalloc(sizeof(AirportWCL::BeaconMetadata) + ieLength));
    if (!metadata) return;
    *metadata = {};
    metadata->ieLength = ieLength;
    metadata->channel = (u8)channel;
    metadata->channelSpec = (u16)(channel | (channel > 14 ? 0xd000 : 0x1000));
    memcpy(metadata->bssid, bssid, sizeof(metadata->bssid));
    metadata->interval = (u16)((u16)frame[32] | ((u16)frame[33] << 8));
    metadata->capability = (u16)((u16)frame[34] | ((u16)frame[35] << 8));
    metadata->noise = -95;
    metadata->snr = (int16_t)(snr > 255 ? 255 : snr);
    metadata->rssi = metadata->snr + metadata->noise;
    if (metadata->rssi > 0) metadata->rssi = 0;
    metadata->flags = AirportWCL::RSSIValid;

    for (u32 offset = 0; offset + 2 <= ieLength; ) {
        const u32 size = (u32)ies[offset + 1] + 2;
        if (size > ieLength - offset) break;
        if (ies[offset] == 0) {
            metadata->ssidLength = (u8)(ies[offset + 1] > sizeof(metadata->ssid)
                ? sizeof(metadata->ssid) : ies[offset + 1]);
            memcpy(metadata->ssid, ies + offset + 2, metadata->ssidLength);
            metadata->flags |= AirportWCL::SSIDPresent;
            break;
        }
        offset += size;
    }

    memcpy(metadata + 1, ies, ieLength);
    metadata->ieLength = (u32)AirportWCL::selectWPA2TransitionMode(
        reinterpret_cast<u8 *>(metadata + 1), ieLength);
    const size_t messageLength = sizeof(*metadata) + metadata->ieLength;
#if QCA_NATIVE_JOIN_TEST
    if ((frame[0] & 0xfc) == 0x80) {
        fRssi = metadata->rssi;
        fNetIf->recordBeacon(bssid, frame, frameLength,
                             reinterpret_cast<const u8 *>(metadata), messageLength);
    }
#endif
    const IOReturn postStatus = postMessage(fNetIf, AirportWCL::ScanResult, metadata, messageLength, true);
    if (fHalDevice) {
        auto *hal = static_cast<QCAPCIDevice*>(fHalDevice);
        hal->setDiagProp("QCABeaconPostCount", ++fDiagBeaconPostCount);
        hal->setDiagProp("QCABeaconPostStatus", (u32)postStatus);
        hal->setDiagProp("QCAMgmtLastChan", channel);
    }
    IOFree(metadata, sizeof(*metadata) + ieLength);
}

bool AirportQCA::initPCIPowerManagement(IOPCIDevice *pci)
{
    /* Rewrite PCI Command (BusMaster | Memory | MemWrInvalidate, IO off) and
       force D0 via PMCSR + 10 ms settle before first MMIO access. */
    QCAPCIDevice::restorePciPowerAndCommand(pci, false);

    PMinit();
    pci->joinPMtree(this);
    const IOReturn regRet = registerPowerDriver(this, sQCAPowerStates, kQCAPowerStateCount);
    fSleepState.pmInitialized = (regRet == IOPMNoErr);
    pci->setProperty("QCAPMRegRet", (UInt64)(UInt32)regRet, 32);
    pci->setProperty("QCAPMRegistered", fSleepState.pmInitialized);
    if (!fSleepState.pmInitialized) {
        qca_err("registerPowerDriver failed: reg=0x%x", regRet);
        PMstop();
    }
    return true;
}

IOReturn AirportQCA::powerStateAction(OSObject *owner, void *ordinal, void *source, void *, void *)
{
    AirportQCA *self = OSDynamicCast(AirportQCA, owner);
    if (!self) return kIOReturnBadArgument;
    if (self->isInactive() || !self->fHardwareReady) return kIOReturnNotReady;

    const bool sleeping = reinterpret_cast<uintptr_t>(ordinal) == kQCAPowerStateOff;
    if (sleeping == self->fSleepState.suspended) return kIOReturnSuccess;

    if (self->fPciNub) {
        self->fPciNub->setProperty("QCAPowerEventSource",
                                  source == self->fNetIf ? "skywalk-interface" : "controller");
    }
    if (sleeping) {
        self->sleepGated();
    } else {
        self->resumeGated();
    }
    return kIOReturnSuccess;
}

void AirportQCA::sleepGated()
{
    auto *hal = static_cast<QCAPCIDevice *>(fHalDevice);
    if (!fSleepState.beginSleep(fPowerState == kQCAPowerStateOn, fDriverAvailable)) {
        return;
    }

    fPowerState = kQCAPowerStateOff;
    if (fPciNub) {
        fPciNub->setProperty("QCASleepCount", (UInt64)fSleepState.sleepCount, 32);
        fPciNub->setProperty("QCAPowerState", "sleeping");
    }

    if (fWatchdogTimer) {
        fWatchdogTimer->cancelTimeout();
    }

    if (fScanPending) {
        if (hal) (void)hal->abortScan();
        notifyScanComplete(kIOReturnAborted);
    }

    if (hal) {
#if QCA_NATIVE_JOIN_TEST
        u8 prevBssid[6] = {};
        memcpy(prevBssid, fConnectedBssid, sizeof(prevBssid));
        hal->disassociate();
        if (fLinkActive) {
            notifyStationDisconnected(prevBssid, 3, false);
        }
#else
        hal->disassociate();
#endif
    }

#ifdef IO80211FAMILY_V2
    if (fDriverAvailable) {
        postDriverAvailability(false);
    }
#endif
    setLinkStatus(kIONetworkLinkValid);
    fLinkActive = false;

    if (fInterruptSource) {
        fInterruptSource->disable();
    }
    if (hal) {
        hal->prepareForSleep();
    }
}

void AirportQCA::resumeGated()
{
    auto *hal = static_cast<QCAPCIDevice *>(fHalDevice);
    if (!fSleepState.beginWake()) {
        return;
    }

    if (fPciNub) {
        fPciNub->setProperty("QCAWakeCount", (UInt64)fSleepState.wakeCount, 32);
        fPciNub->setProperty("QCAPowerState", "waking");
    }

    bool ok = (hal != nullptr) && hal->restorePciForWake();
    if (fInterruptSource) {
        fInterruptSource->enable();
    }
    if (ok) {
        ok = hal->finishWake();
    }

    bool restoreAvail = false;
    bool restoreRadio = false;
    fSleepState.completeWake(restoreAvail, restoreRadio);

    if (!ok) {
        qca_err("Wake recovery failed");
        fPowerState = kQCAPowerStateOff;
        setLinkStatus(kIONetworkLinkValid);
        if (fPciNub) fPciNub->setProperty("QCAPowerState", "wake-failed");
        return;
    }

    uint8_t hardwareAddress[sizeof(fMacAddress.bytes)] = {};
    hal->getMacAddress(hardwareAddress);
    uint8_t macBits = 0;
    for (unsigned i = 0; i < sizeof(hardwareAddress); ++i) macBits |= hardwareAddress[i];
    if (macBits && memcmp(fMacAddress.bytes, hardwareAddress, sizeof(hardwareAddress)) != 0) {
#ifdef IO80211FAMILY_V2
        setHardwareAddress(hardwareAddress, sizeof(hardwareAddress));
#else
        IOEthernetAddress addr;
        memcpy(addr.bytes, hardwareAddress, sizeof(addr.bytes));
        setHardwareAddress(&addr);
#endif
    }

    if (fWatchdogTimer) {
        fWatchdogTimer->setTimeoutMS(kWatchDogPeriodMs);
    }

    if (restoreRadio || restoreAvail) {
        if (fBSDInterface) {
            enable(fBSDInterface);
        } else {
            fPowerState = kQCAPowerStateOn;
            hal->start();
            setLinkStatus(kIONetworkLinkValid);
            fLinkActive = false;
#ifdef IO80211FAMILY_V2
            if (restoreAvail && !fDriverAvailable) {
                postDriverAvailability(true);
            }
#endif
        }
    } else {
        fPowerState = kQCAPowerStateOff;
        setLinkStatus(kIONetworkLinkValid);
    }

    if (fPciNub) {
        fPciNub->setProperty("QCAPowerState", "awake");
        hal->setDiagStr("QCAWakeStage", "done");
    }
}

IOReturn AirportQCA::setPowerState(unsigned long powerStateOrdinal, IOService *whatDevice)
{
    (void)whatDevice;
    handlePowerState(powerStateOrdinal, this);
    return IOPMAckImplied;
}

void AirportQCA::handlePowerState(unsigned long ordinal, IOService *source)
{
    if (ordinal >= kQCAPowerStateCount || isInactive() || !fHardwareReady || !fCommandGate) {
        return;
    }
    fCommandGate->runAction(powerStateAction, reinterpret_cast<void *>(uintptr_t(ordinal)), source);
}

void AirportQCA::interfaceSetChannel(UInt32 channel)
{
    if (channel == 0 || channel > 196) return;
    fChannel = channel;
    if (!fSleepState.suspended && fHalDevice) {
        static_cast<QCAPCIDevice *>(fHalDevice)->setChannel(channel);
    }
}

void AirportQCA::interfaceSetPower(bool enabled)
{
    if (fBSDInterface) {
        if (enabled && (fPowerState != kQCAPowerStateOn || !fDriverAvailable)) {
            enable(fBSDInterface);
        } else if (!enabled && (fPowerState != kQCAPowerStateOff || fDriverAvailable)) {
            disable(fBSDInterface);
        }
    }
    fPowerState = enabled ? kQCAPowerStateOn : kQCAPowerStateOff;
}

#ifdef IO80211FAMILY_V2
IOReturn AirportQCA::postDriverAvailabilityGated(OSObject *owner, void *arg0, void *, void *, void *)
{
    AirportQCA *driver = OSDynamicCast(AirportQCA, owner);
    return driver ? driver->postDriverAvailability(arg0 != nullptr) : kIOReturnNotReady;
}

IOReturn AirportQCA::postDriverAvailability(bool ready)
{
    if (!fNetIf) return kIOReturnNotReady;
    if (fWorkQueue && !fWorkQueue->inGate()) {
        return fCommandGate
            ? fCommandGate->runAction(postDriverAvailabilityGated, reinterpret_cast<void *>(uintptr_t(ready)))
            : kIOReturnNotReady;
    }
    if (ready) {
        uint32_t reset = 1;
        postMessage(fNetIf, AirportWCL::ResetInterface, &reset, sizeof(reset), true);
    }
    AirportWCL::DriverAvailability event = {};
    event.version = 3;
    event.available = ready ? 1U : 0U;
    event.reason = ready ? 0xe0821803U : 0xe0821804U;
    IOReturn ret = postMessage(fNetIf, AirportWCL::DriverAvailable, &event, sizeof(event), true);
    fDriverAvailable = ready;
    if (fHalDevice) {
        static_cast<QCAPCIDevice *>(fHalDevice)->setDiagProp("QCADriverAvail", ready ? 1U : 0U);
    }
    return ret;
}
#endif

IOReturn AirportQCA::prepareSkywalkBSDInterface(ifnet_t interface)
{
    return fCommandGate && interface
        ? fCommandGate->runAction(qcaPrepareBSDInterface, interface)
        : kIOReturnNotReady;
}

#ifdef IO80211FAMILY_V2
bool AirportQCA::initCCLogs()
{
    if (fDriverLogger) {
        return true;
    }

    /* Runs at the controller's late start stage: the IOResourceMatch=IOBSD
       gate on the AirportQCA personality keeps this out of the early boot
       stage, so the WCL/Skywalk environment exists here — the same stage
       AirportItlwm runs its initCCLogs(). The parent's createIOReporters
       consumes getLogger()/getLogPipes() during IO80211Controller::start,
       so everything must be ready before super::start. */
    if (!createWorkQueue() || !getWorkLoop()) {
        qca_err("WCL work queue unavailable");
        return false;
    }

    CCPipeOptions logOptions = {};
    logOptions.pipe_type = 0;
    logOptions.log_data_type = 1;
    logOptions.pipe_size = 0x200000;
    logOptions.min_log_size_notify = 0xccccc;
    logOptions.notify_threshold = 1000;
    strlcpy(logOptions.file_name, "AirportQCA_Logs", sizeof(logOptions.file_name));
    snprintf(logOptions.name, sizeof(logOptions.name), "wlan0");
    strlcpy(logOptions.directory_name, "WiFi", sizeof(logOptions.directory_name));
    logOptions.pad9 = 0x1000000;
    logOptions.pad10 = 2;
    fDriverLogPipe = CCPipe::withOwnerNameCapacity(this,
        "com.ath10k.AirportQCA", "DriverLogs", &logOptions);
    if (!fDriverLogPipe || !fDriverLogPipe->CCPipe::startPipe()) {
        qca_err("DriverLogs pipe setup failed");
        return false;
    }

    CCStreamOptions loggerOptions = {};
    CCStream *logger = CCStream::withPipeAndName(fDriverLogPipe,
        "AirportQCA", &loggerOptions);
    fDriverLogger = OSDynamicCast(CCLogStream, logger);
    if (!fDriverLogger) {
        OSSafeReleaseNULL(logger);
        return false;
    }

    memset(&logOptions, 0, sizeof(logOptions));
    logOptions.pipe_type = 0;
    logOptions.log_data_type = 0;
    logOptions.pipe_size = 0x200000;
    logOptions.min_log_size_notify = 0xccccc;
    logOptions.notify_threshold = 1000;
    strlcpy(logOptions.file_name, "AirportQCA_Datapath",
            sizeof(logOptions.file_name));
    strlcpy(logOptions.directory_name, "WiFi", sizeof(logOptions.directory_name));
    logOptions.pad9 = (uint32_t)(0x202800000 >> 32);
    logOptions.pad10 = (uint32_t)0x202800000;
    fDriverDataPathPipe = CCPipe::withOwnerNameCapacity(this,
        "com.ath10k.AirportQCA", "DatapathEvents", &logOptions);
    if (!fDriverDataPathPipe || !fDriverDataPathPipe->CCPipe::startPipe()) {
        qca_err("DatapathEvents pipe setup failed");
        return false;
    }

    memset(&logOptions, 0, sizeof(logOptions));
    logOptions.pipe_type = 0x200000001;
    logOptions.log_data_type = 2;
    logOptions.pipe_size = 128;
    strlcpy(logOptions.file_name, "StateSnapshots", sizeof(logOptions.file_name));
    strlcpy(logOptions.name, "0", sizeof(logOptions.name));
    strlcpy(logOptions.directory_name, "WiFi", sizeof(logOptions.directory_name));
    fDriverSnapshotsPipe = CCPipe::withOwnerNameCapacity(this,
        "com.ath10k.AirportQCA", "StateSnapshots", &logOptions);
    if (!fDriverSnapshotsPipe || !fDriverSnapshotsPipe->CCPipe::startPipe()) {
        qca_err("StateSnapshots pipe setup failed");
        return false;
    }

    CCStreamOptions faultOptions = {};
    faultOptions.stream_type = 1;
    faultOptions.console_level = 0xFFFFFFFFFFFFFFFF;
    fDriverFaultStream = CCStream::withPipeAndName(fDriverSnapshotsPipe,
        "FaultReporter", &faultOptions);
    CCDataStream *dataStream = OSDynamicCast(CCDataStream, fDriverFaultStream);
    if (!dataStream) {
        qca_err("FaultReporter stream creation failed");
        return false;
    }

    fDriverCoreFaultReporter = CCFaultReporter::withStreamWorkloop(
        dataStream, fWorkQueue);
    if (!fDriverCoreFaultReporter) {
        qca_err("CCFaultReporter creation failed");
        return false;
    }

    fDriverFaultReporter = IO80211FaultReporter::allocWithParams(
        fDriverCoreFaultReporter);
    if (!OSDynamicCast(CommonFaultReporter, fDriverFaultReporter)) {
        qca_err("IO80211FaultReporter creation failed");
        return false;
    }

    return fDriverLogPipe && fDriverDataPathPipe && fDriverSnapshotsPipe &&
           fDriverLogger && fDriverFaultReporter;
}

void AirportQCA::releaseCCLogs()
{
    if (fDriverSnapshotsPipe && fDriverSnapshotsPipe->getWorkLoop()) {
        fDriverSnapshotsPipe->CCPipe::stopPipe();
    }
    if (fDriverDataPathPipe && fDriverDataPathPipe->getWorkLoop()) {
        fDriverDataPathPipe->CCPipe::stopPipe();
    }
    if (fDriverLogPipe && fDriverLogPipe->getWorkLoop()) {
        fDriverLogPipe->CCPipe::stopPipe();
    }
    OSSafeReleaseNULL(fDriverFaultReporter);
    OSSafeReleaseNULL(fDriverCoreFaultReporter);
    OSSafeReleaseNULL(fDriverFaultStream);
    OSSafeReleaseNULL(fDriverLogger);
    OSSafeReleaseNULL(fDriverLogPipe);
    OSSafeReleaseNULL(fDriverDataPathPipe);
    OSSafeReleaseNULL(fDriverSnapshotsPipe);
}
#endif

#ifdef IO80211FAMILY_V2
bool AirportQCA::isCommandProhibited(int) { return false; }
SInt32 AirportQCA::enableFeature(IO80211FeatureCode code, void *data)
{
    qca_info("enableFeature: code=%d", (int)code);
    return kIOReturnSuccess;
}
SInt32 AirportQCA::handleCardSpecific(IO80211SkywalkInterface *, unsigned long, void *, bool) { return kIOReturnUnsupported; }
IOReturn AirportQCA::getDRIVER_VERSION(IO80211SkywalkInterface *, apple80211_version_data *d) { if (!d) return kIOReturnBadArgument; memset(d, 0, sizeof(*d)); d->version = APPLE80211_VERSION; d->string_len = (u_int16_t)snprintf(d->string, sizeof(d->string), "AirportQCA Tahoe"); return kIOReturnSuccess; }
IOReturn AirportQCA::getHARDWARE_VERSION(IO80211SkywalkInterface *, apple80211_version_data *d) { if (!d) return kIOReturnBadArgument; memset(d, 0, sizeof(*d)); d->version = APPLE80211_VERSION; d->string_len = (u_int16_t)snprintf(d->string, sizeof(d->string), "Qualcomm Atheros QCA9377"); return kIOReturnSuccess; }
IOReturn AirportQCA::getCARD_CAPABILITIES(IO80211SkywalkInterface *, apple80211_capability_data *d)
{
    if (!d) return kIOReturnBadArgument;
    fillCardCapabilities(d);
    return kIOReturnSuccess;
}
IOReturn AirportQCA::getPOWER(IO80211SkywalkInterface *, apple80211_power_data *d) { if (!d) return kIOReturnBadArgument; memset(d, 0, sizeof(*d)); d->version = APPLE80211_VERSION; d->num_radios = 1; d->power_state[0] = fPowerState == kQCAPowerStateOn ? APPLE80211_POWER_ON : APPLE80211_POWER_OFF; return kIOReturnSuccess; }
IOReturn AirportQCA::setPOWER(IO80211SkywalkInterface *, apple80211_power_data *d) { if (!d) return kIOReturnBadArgument; interfaceSetPower(d->power_state[0] != APPLE80211_POWER_OFF); return kIOReturnSuccess; }
IOReturn AirportQCA::getCOUNTRY_CODE(IO80211SkywalkInterface *, apple80211_country_code_data *d)
{
    if (!d) return kIOReturnBadArgument;
    memset(d, 0, sizeof(*d));
    d->version = APPLE80211_VERSION;
    memcpy(d->cc, fCountryCode, 3);
    return kIOReturnSuccess;
}
IOReturn AirportQCA::setCOUNTRY_CODE(IO80211SkywalkInterface *, apple80211_country_code_data *d)
{
    if (!d) return kIOReturnBadArgument;
    if (d->cc[0] && d->cc[0] != 'x' && d->cc[0] != 'X' &&
        (fCountryCode[0] != (char)d->cc[0] || fCountryCode[1] != (char)d->cc[1])) {
        fCountryCode[0] = (char)d->cc[0];
        fCountryCode[1] = (char)d->cc[1];
        fCountryCode[2] = '\0';
        if (fNetIf) {
            fNetIf->postMessage(APPLE80211_M_COUNTRY_CODE_CHANGED, nullptr, 0, false);
        }
    }
    return kIOReturnSuccess;
}
IOReturn AirportQCA::setGET_DEBUG_INFO(IO80211SkywalkInterface *, apple80211_debug_command *) { return kIOReturnUnsupported; }
CCLogStream *AirportQCA::getLogger() const { return fDriverLogger; }
CommonFaultReporter *AirportQCA::getFaultReporterFromDriver() { return fDriverFaultReporter; }

bool AirportQCA::getLogPipes(CCPipe **logPipe, CCPipe **eventPipe,
                             CCPipe **snapshotsPipe)
{
    bool found = false;
    if (logPipe) {
        *logPipe = fDriverLogPipe;
        found = true;
    }
    if (eventPipe) {
        *eventPipe = fDriverDataPathPipe;
        found = true;
    }
    if (snapshotsPipe) {
        *snapshotsPipe = fDriverSnapshotsPipe;
        found = true;
    }
    return found;
}
UInt32 AirportQCA::hardwareOutputQueueDepth() { return 64; }
SInt32 AirportQCA::performCountryCodeOperation(IO80211CountryCodeOp) { return kIOReturnSuccess; }
SInt32 AirportQCA::monitorModeSetEnabled(bool, unsigned int) { return kIOReturnUnsupported; }

#else
// -------------------------------------------------------
// IO80211Controller pure virtual overrides
// -------------------------------------------------------

SInt32 AirportQCA::stopDMA()
{
    qca_info("stopDMA");
    if (fHalDevice) {
        static_cast<QCAPCIDevice*>(fHalDevice)->stop();
    }
    return kIOReturnSuccess;
}

UInt32 AirportQCA::hardwareOutputQueueDepth(IO80211Interface *interface)
{
    return 0; /* No internal queue — packets forwarded directly to CE pipes */
}

SInt32 AirportQCA::performCountryCodeOperation(IO80211Interface *interface, IO80211CountryCodeOp op)
{
    qca_info("performCountryCodeOperation: op=%d", (int)op);
    return kIOReturnSuccess;
}

SInt32 AirportQCA::enableFeature(IO80211FeatureCode code, void *data)
{
    qca_info("enableFeature: code=%d", (int)code);
    return kIOReturnSuccess;
}

// -------------------------------------------------------
// IO80211Controller virtual overrides (concrete stubs)
// -------------------------------------------------------

int AirportQCA::bpfOutputPacket(OSObject *obj, UInt type, mbuf_t m)
{
    if (m) freePacket(m);
    return 0;
}

IOReturn AirportQCA::getHardwareAddressForInterface(IO80211Interface *interface, IOEthernetAddress *addr)
{
    return getHardwareAddress(addr);
}

SInt32 AirportQCA::monitorModeSetEnabled(IO80211Interface *interface, bool enabled, UInt channel)
{
    qca_info("monitorModeSetEnabled: enabled=%d ch=%u", enabled, channel);
    return kIOReturnSuccess;
}

void AirportQCA::requestPacketTx(void *data, UInt length)
{
    /* Intentionally empty — packet Tx driven by outputPacket */
}

SInt32 AirportQCA::enableVirtualInterface(IO80211VirtualInterface *vif)
{
    return kIOReturnUnsupported;
}

SInt32 AirportQCA::disableVirtualInterface(IO80211VirtualInterface *vif)
{
    return kIOReturnUnsupported;
}

IO80211VirtualInterface* AirportQCA::createVirtualInterface(ether_addr *addr, UInt role)
{
    return nullptr; /* P2P / AWDL virtual interfaces not supported */
}

SInt32 AirportQCA::apple80211VirtualRequest(UInt request_type, int request_number, IO80211VirtualInterface *vif, void *data)
{
    return kIOReturnUnsupported;
}

#endif
