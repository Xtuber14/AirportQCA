//
//  AirportQCA.hpp
//  AirportQCA - Qualcomm Atheros QCA9377 Native macOS Driver
//
//  Main IO80211Controller driver class for Qualcomm Atheros QCA9377.
//

#ifndef _AIRPORT_QCA_HPP_
#define _AIRPORT_QCA_HPP_

#include "Apple80211/Apple80211.h"
#ifdef IO80211FAMILY_V2
#if __IO80211_TARGET == __MAC_15_2
#include "Apple80211/macOS15/FaultReporter.h"
#else
#include "Apple80211/macOS26/FaultReporter.h"
#endif
#endif
#include "include/qca_compat.h"
#include "include/qca_hw.h"
#include "include/qca_regs.h"
#include "hw/QCAPciPower.hpp"

#include <IOKit/pci/IOPCIDevice.h>
#include <IOKit/IOLib.h>
#include <IOKit/IOCommandGate.h>
#include <IOKit/IOTimerEventSource.h>
#include <IOKit/IOFilterInterruptEventSource.h>
#include <libkern/c++/OSString.h>

class AirportQCAInterface;
class AirportQCAEthernetInterface;
class QCAPCIDevice;
class QCAPCIProvider;

enum {
    kQCAPowerStateOff = 0,
    kQCAPowerStateOn  = 1,
    kQCAPowerStateCount
};

class AirportQCA : public IO80211Controller {
    OSDeclareDefaultStructors(AirportQCA)

public:
    virtual bool init(OSDictionary *properties = nullptr) APPLE_KEXT_OVERRIDE;
    virtual void free() APPLE_KEXT_OVERRIDE;

    virtual IOService* probe(IOService *provider, SInt32 *score) APPLE_KEXT_OVERRIDE;
    virtual bool start(IOService *provider) APPLE_KEXT_OVERRIDE;
    virtual void stop(IOService *provider) APPLE_KEXT_OVERRIDE;

#ifdef IO80211FAMILY_V2
    virtual void _RESERVEDIONetworkController2() __asm__("__ZN19IONetworkController11outputStartEP18IONetworkInterfacej") APPLE_KEXT_OVERRIDE;
    virtual void _RESERVEDIONetworkController3() __asm__("__ZN19IONetworkController27setInputPacketPollingEnableEP18IONetworkInterfaceb") APPLE_KEXT_OVERRIDE;
    virtual void _RESERVEDIONetworkController4() __asm__("__ZN19IONetworkController16pollInputPacketsEP18IONetworkInterfacejP11IOMbufQueuePv") APPLE_KEXT_OVERRIDE;
    virtual void _RESERVEDIONetworkController5() __asm__("__ZN19IONetworkController28networkInterfaceNotificationEP18IONetworkInterfacejPv") APPLE_KEXT_OVERRIDE;
    virtual IOReturn enable(IONetworkInterface *netif) APPLE_KEXT_OVERRIDE;
    virtual IOReturn disable(IONetworkInterface *netif) APPLE_KEXT_OVERRIDE;
#else
    virtual IOReturn enable(IONetworkInterface *netif) APPLE_KEXT_OVERRIDE;
    virtual IOReturn disable(IONetworkInterface *netif) APPLE_KEXT_OVERRIDE;
#endif

    virtual IOReturn getHardwareAddress(IOEthernetAddress *addrP) APPLE_KEXT_OVERRIDE;
#ifndef IO80211FAMILY_V2
    virtual IOReturn setHardwareAddress(const IOEthernetAddress *addrP) APPLE_KEXT_OVERRIDE;
#else
    virtual IOReturn setHardwareAddress(const void *addr, UInt32 addrBytes) APPLE_KEXT_OVERRIDE;
#endif

    virtual UInt32 outputPacket(mbuf_t m, void *param) APPLE_KEXT_OVERRIDE;
    SInt32 dispatchApple80211Request(unsigned int requestType, int requestNumber, void *data,
                                     UInt32 requestedChannel = 0);
#ifndef IO80211FAMILY_V2
    virtual int outputRaw80211Packet(IO80211Interface *interface, mbuf_t m) APPLE_KEXT_OVERRIDE;
    virtual bool useAppleRSNSupplicant(IO80211Interface *interface) APPLE_KEXT_OVERRIDE;
    virtual SInt32 apple80211Request(unsigned int request_type, int request_number,
                                    IO80211Interface *interface, void *data) APPLE_KEXT_OVERRIDE;
#endif

    virtual IONetworkInterface* createInterface() APPLE_KEXT_OVERRIDE;
    virtual bool configureInterface(IONetworkInterface *netif) APPLE_KEXT_OVERRIDE;

    virtual const OSString* newVendorString() const APPLE_KEXT_OVERRIDE;
    virtual const OSString* newModelString() const APPLE_KEXT_OVERRIDE;

    virtual IOWorkLoop* getWorkLoop() const APPLE_KEXT_OVERRIDE;
    virtual bool createWorkLoop() APPLE_KEXT_OVERRIDE;
#ifdef IO80211FAMILY_V2
    virtual bool createWorkQueue() APPLE_KEXT_OVERRIDE;
    virtual IO80211WorkQueue* getWorkQueue() const APPLE_KEXT_OVERRIDE;
#endif

    virtual bool setLinkStatus(
        UInt32 status,
        const IONetworkMedium *activeMedium = 0,
        UInt64 speed = 0,
        OSData *data = 0) APPLE_KEXT_OVERRIDE;

    virtual IOReturn setPowerState(unsigned long powerStateOrdinal, IOService *whatDevice) APPLE_KEXT_OVERRIDE;

#ifdef IO80211FAMILY_V2
    virtual bool isCommandProhibited(int command) APPLE_KEXT_OVERRIDE;
    virtual SInt32 handleCardSpecific(IO80211SkywalkInterface *interface, unsigned long request,
                                     void *data, bool set) APPLE_KEXT_OVERRIDE;
    virtual IOReturn getDRIVER_VERSION(IO80211SkywalkInterface *, apple80211_version_data *) APPLE_KEXT_OVERRIDE;
    virtual IOReturn getHARDWARE_VERSION(IO80211SkywalkInterface *, apple80211_version_data *) APPLE_KEXT_OVERRIDE;
    virtual IOReturn getCARD_CAPABILITIES(IO80211SkywalkInterface *, apple80211_capability_data *) APPLE_KEXT_OVERRIDE;
    virtual IOReturn getPOWER(IO80211SkywalkInterface *, apple80211_power_data *) APPLE_KEXT_OVERRIDE;
    virtual IOReturn setPOWER(IO80211SkywalkInterface *, apple80211_power_data *) APPLE_KEXT_OVERRIDE;
    virtual IOReturn getCOUNTRY_CODE(IO80211SkywalkInterface *, apple80211_country_code_data *) APPLE_KEXT_OVERRIDE;
    virtual IOReturn setCOUNTRY_CODE(IO80211SkywalkInterface *, apple80211_country_code_data *) APPLE_KEXT_OVERRIDE;
    virtual IOReturn setGET_DEBUG_INFO(IO80211SkywalkInterface *, apple80211_debug_command *) APPLE_KEXT_OVERRIDE;
    virtual CCLogStream *getLogger() const APPLE_KEXT_OVERRIDE;
    virtual CommonFaultReporter *getFaultReporterFromDriver() APPLE_KEXT_OVERRIDE;
    virtual bool getLogPipes(CCPipe **logPipe, CCPipe **eventPipe,
                             CCPipe **snapshotsPipe) APPLE_KEXT_OVERRIDE;
    virtual UInt32 hardwareOutputQueueDepth() APPLE_KEXT_OVERRIDE;
    virtual SInt32 performCountryCodeOperation(IO80211CountryCodeOp) APPLE_KEXT_OVERRIDE;
    virtual SInt32 monitorModeSetEnabled(bool enabled, unsigned int channel) APPLE_KEXT_OVERRIDE;
#else
    /* Legacy IO80211Controller hooks retained for non-Tahoe builds. */
    virtual SInt32 stopDMA() APPLE_KEXT_OVERRIDE;
    virtual UInt32 hardwareOutputQueueDepth(IO80211Interface *interface) APPLE_KEXT_OVERRIDE;
    virtual SInt32 performCountryCodeOperation(IO80211Interface *interface, IO80211CountryCodeOp op) APPLE_KEXT_OVERRIDE;

    /* IO80211Controller virtual overrides (non-pure, but needed for concrete instantiation) */
    virtual int bpfOutputPacket(OSObject *obj, UInt type, mbuf_t m) APPLE_KEXT_OVERRIDE;
    virtual IOReturn getHardwareAddressForInterface(IO80211Interface *interface, IOEthernetAddress *addr) APPLE_KEXT_OVERRIDE;
    virtual SInt32 monitorModeSetEnabled(IO80211Interface *interface, bool enabled, UInt channel) APPLE_KEXT_OVERRIDE;
    virtual void requestPacketTx(void *data, UInt length) APPLE_KEXT_OVERRIDE;
    virtual SInt32 enableVirtualInterface(IO80211VirtualInterface *vif) APPLE_KEXT_OVERRIDE;
    virtual SInt32 disableVirtualInterface(IO80211VirtualInterface *vif) APPLE_KEXT_OVERRIDE;
    virtual IO80211VirtualInterface* createVirtualInterface(ether_addr *addr, UInt role) APPLE_KEXT_OVERRIDE;
    virtual SInt32 apple80211VirtualRequest(UInt request_type, int request_number, IO80211VirtualInterface *vif, void *data) APPLE_KEXT_OVERRIDE;
#endif
    virtual SInt32 enableFeature(IO80211FeatureCode code, void *data) APPLE_KEXT_OVERRIDE;

    /* Hardware & interrupt handling */
    static bool interruptFilter(OSObject *owner, IOFilterInterruptEventSource *src);
    static void interruptAction(OSObject *owner, IOInterruptEventSource *src, int count);
    void handleHardwareInterrupt();

    /* Watchdog & Periodic Timers */
    void watchdogAction(IOTimerEventSource *timer);
    IOReturn requestScan(const u8 *channels);
    IOReturn abortScan();
    void notifyScanComplete(IOReturn status = kIOReturnSuccess);
#if QCA_NATIVE_JOIN_TEST
    IOReturn abortStationJoin();
    void notifyStationAssociated(const u8 *bssid, const u8 *rsnIE, u16 rsnLen);
    void notifyStationConnected(const u8 *bssid, const u8 *ssid, u32 ssidLength, u32 channel,
                                u32 linkRateMbps = 54, bool isHt = false, bool isVht = false,
                                u8 maxMcs = 0, u8 bwMHz = 20);
    void notifyStationDisconnected(const u8 *bssid, u16 reason, bool unexpected);
    void notifyStationJoinResult(IOReturn status, const u8 *bssid, bool aborted);
    void deliverRxPacket(const uint8_t *ethFrame, size_t ethLength);
    const u8 *connectedBssid() const { return fLinkActive ? fConnectedBssid : nullptr; }
    bool isLinkActive() const { return fLinkActive; }
    u32 linkRateMbps() const { return fLinkRateMbps; }
    bool linkIsHt() const { return fLinkIsHt; }
    bool linkIsVht() const { return fLinkIsVht; }
    u8 linkMaxMcs() const { return fLinkMaxMcs; }
    u8 linkBwMHz() const { return fLinkBwMHz; }
    const u64 *txTrafficCounters() const { return fTxPackets; }
    const u64 *rxTrafficCounters() const { return fRxPackets; }
    IOReturn copyExtendedBssInfo(void *data, size_t capacity);
#endif
    void reportScanBeacon(const u8 *frame, u32 frameLength, u32 channel, u32 snr);
    IOReturn prepareSkywalkBSDInterface(ifnet_t interface);
    AirportQCAInterface *getSkywalkInterface() const { return fNetIf; }

private:
    friend class AirportQCAInterface;
    static IOReturn scanAction(OSObject *owner, void *channels, void *abort, void *, void *);
#if QCA_NATIVE_JOIN_TEST
    static IOReturn stationJoinAction(OSObject *owner, void *request, void *channel, void *, void *);
#endif
    bool createMediumTables(const IONetworkMedium **primary);
    bool initPCIPowerManagement(IOPCIDevice *pci);
    void handlePowerState(unsigned long ordinal, IOService *source);
    static IOReturn powerStateAction(OSObject *owner, void *ordinal, void *source, void *, void *);
    void sleepGated();
    void resumeGated();
#ifdef IO80211FAMILY_V2
    bool initCCLogs();
    void releaseCCLogs();
    IOReturn postDriverAvailability(bool ready);
    static IOReturn postDriverAvailabilityGated(OSObject *owner, void *arg0, void *, void *, void *);
#endif
    void interfaceSetChannel(UInt32 channel);
    void interfaceSetPower(bool enabled);

    IOPCIDevice               *fPciNub;
    AirportQCAInterface       *fNetIf;
    AirportQCAEthernetInterface *fBSDInterface;
    IOWorkLoop                *fWorkLoop;
    IO80211WorkQueue          *fWorkQueue;
    IOCommandGate             *fCommandGate;
    IOFilterInterruptEventSource *fInterruptSource;
    IOTimerEventSource        *fWatchdogTimer;

    IOEthernetAddress          fMacAddress;
    uint32_t                   fPowerState;
    bool                       fHardwareReady = false;
    QCAPciPower::SleepStateTracker fSleepState;
    UInt32                     fCurrentLinkStatus;
    bool                       fInSetLinkStatus;
    bool                       fLinkActive;
    bool                       fDriverAvailable;
    bool                       fScanPending;
    char                       fCountryCode[4];
    uint32_t                   fDiagScanReqCount;
    uint32_t                   fDiagBeaconPostCount;
    uint32_t                   fDiagScanDoneCount;
    uint32_t                   fChannel;
    int32_t                    fRssi;
    int32_t                    fNoise;
    u8                         fConnectedBssid[6];
    u8                         fConnectedSsid[32];
    u32                        fConnectedSsidLen;
    u32                        fLinkRateMbps = 54;
    bool                       fLinkIsHt = false;
    bool                       fLinkIsVht = false;
    u8                         fLinkMaxMcs = 0;
    u8                         fLinkBwMHz = 20;
    u8                         fAssocRsnIE[257];
    u16                        fAssocRsnIELen;
    u16                        fAuthLower;
    u16                        fAuthUpper;
    u64                        fTxPackets[4];
    u64                        fRxPackets[4];

    /* QCA Hardware state */
    void                      *fHalDevice;

#ifdef IO80211FAMILY_V2
    /* Tahoe WCL logging and fault-reporting hooks */
    CCPipe                    *fDriverLogPipe;
    CCPipe                    *fDriverDataPathPipe;
    CCPipe                    *fDriverSnapshotsPipe;
    CCLogStream               *fDriverLogger;
    CCStream                  *fDriverFaultStream;
    CCFaultReporter           *fDriverCoreFaultReporter;
    IO80211FaultReporter      *fDriverFaultReporter;
#endif
};

#endif /* _AIRPORT_QCA_HPP_ */
