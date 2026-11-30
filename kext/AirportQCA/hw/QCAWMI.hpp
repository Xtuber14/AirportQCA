//
//  QCAWMI.hpp
//  AirportQCA - Qualcomm Atheros QCA9377 Native macOS Driver
//
//  WMI-TLV control plane engine for QCA9377.
//

#ifndef _QCA_WMI_HPP_
#define _QCA_WMI_HPP_

#include "../include/qca_compat.h"
#include "../include/qca_hw.h"
#include "../include/Apple80211/Apple80211.h"
#include <IOKit/IOBufferMemoryDescriptor.h>
#include "QCAJoinDiag.hpp"
#if QCA_NATIVE_JOIN_TEST
#include "QCARsn.hpp"
#include "QCAStationManagement.hpp"
#include "QCAWpa2.hpp"
#endif

class QCAPCIDevice;
#if QCA_NATIVE_JOIN_TEST
namespace QCAHTTRx { struct Payload; }
#endif

/* WMI Command IDs */
enum wmi_cmd_id {
    WMI_INIT_CMDID                      = 0x0001,
    WMI_START_SCAN_CMDID                = 0x3001,
    WMI_STOP_SCAN_CMDID                 = 0x3002,
    WMI_PDEV_SET_REGDOMAIN_CMDID        = 0x4001,
    WMI_PDEV_SET_PARAM_CMDID            = 0x4003,
    WMI_VDEV_CREATE_CMDID               = 0x5001,
    WMI_VDEV_DELETE_CMDID               = 0x5002,
    WMI_VDEV_START_REQUEST_CMDID        = 0x5003,
    WMI_VDEV_RESTART_REQUEST_CMDID      = 0x5004,
    WMI_VDEV_UP_CMDID                   = 0x5005,
    WMI_VDEV_STOP_CMDID                 = 0x5006,
    WMI_VDEV_DOWN_CMDID                 = 0x5007,
    WMI_VDEV_SET_PARAM_CMDID            = 0x5008,
    WMI_VDEV_INSTALL_KEY_CMDID          = 0x5009,
    WMI_PEER_CREATE_CMDID               = 0x6001,
    WMI_PEER_DELETE_CMDID               = 0x6002,
    WMI_PEER_SET_PARAM_CMDID            = 0x6004,
    WMI_PEER_ASSOC_CMDID                = 0x6005,
    WMI_STA_POWERSAVE_MODE_CMDID        = 0x9001,
    WMI_STA_POWERSAVE_PARAM_CMDID       = 0x9002,
};

/* WMI-TLV Header (struct wmi_tlv in ath10k wmi-tlv.h: len before tag) */
struct wmi_tlv {
    __le16 len;
    __le16 tag;
} __attribute__((packed));

class QCAWMI {
public:
    QCAWMI(QCAPCIDevice *pci);
    ~QCAWMI();

    bool init();
    void setEndpoint(u8 eid) { fEndpoint = eid; }

    int sendInitCmd();
    int waitServiceReady();
    int waitReady(u8 mac[6]);
    bool resetRxFilter(const u8 mac[6]);
#if QCA_ATH10K_RADIO_TEST
    bool configureRadioChains();
#endif
    void configureActiveScan();
    void pollEvents();
    int createVdev(u32 vdevId, const u8 *mac);
    int startVdev(u32 vdevId, u32 channel, u32 chWidth,
                  const u8 *ssid = nullptr, u32 ssidLength = 0);
    int stopVdev(u32 vdevId);
    IOReturn startScan(const u8 *channels);
    IOReturn abortScan();
#if QCA_NATIVE_JOIN_TEST
    IOReturn beginStationJoin(const apple80211_assoc_data &request, u32 channel, const u8 *station);
    IOReturn abortStationJoin(bool voluntaryLeave = false);
    bool configureStationVdev(u32 vdevId, bool enablePs);
    void processStationPeerEvent(const u8 *message, u32 length);
    void processStationSecurityIndication(const u8 *message, u32 length);
    bool processStationData(const QCAHTTRx::Payload &payload);
    void notifyDataTxComplete(u16 msduId, u8 txStatus);
    void notifyManagementTxComplete(u32 id, u32 status);
    void handleFirmwareCrash();
    u8 activeStationVdevId() const;
#endif
    int createPeer(u32 vdevId, const u8 *peerMac);
    int associatePeer(u32 vdevId, const u8 *peerMac, apple80211_assoc_data *assoc);
    int installKey(u32 vdevId, apple80211_key *key);

private:
#if QCA_ATH10K_RADIO_TEST || QCA_NATIVE_JOIN_TEST
    int sendTripleParamCmd(u32 cmdId, u16 tag, u32 first, u32 second, u32 third);
#endif
#if QCA_ATH10K_RADIO_TEST
    int setPdevParam(u32 parameter, u32 value);
#endif
#if QCA_NATIVE_JOIN_TEST
    int setVdevParam(u32 vdevId, u32 parameter, u32 value);
    int setStaPsMode(u32 vdevId, u32 mode);
    int setStaPsParam(u32 vdevId, u32 parameter, u32 value);
#endif
    int sendWmiCmd(u32 cmdId, const void *payload, u32 len);
    int receiveEvent(u32 expectedEvent, void *payload, u32 *length);
    int receiveEventLocked(u32 expectedEvent, void *payload, u32 *length);
    int deleteVdev(u32 vdevId);
    int sendWmiEcho(u32 barrierValue);
    bool confirmWmiEcho(u32 barrierValue, const char *statusProperty);
    int programTestScanChannels();
    int sendVdevStart(u32 vdevId, u32 channel, u32 width, const u8 *ssid, u32 ssidLength,
                      u32 phyMode = UINT32_MAX, u32 centerFreq1 = 0,
                      bool allowHt = false, bool allowVht = false);
#if QCA_NATIVE_JOIN_TEST
    enum class JoinStage : u8 {
        Idle, WaitingForScan, ResettingVdev, Starting, MappingPeer, Authenticating, SendAssociation,
        Associating, ConfigureFirmware, AwaitStationEcho,
        AwaitEapolM1, AwaitEapolM3, AwaitEapolM4Tx, AwaitPairwiseSecInd,
        AwaitGroupSecInd, AwaitConnectEcho, Connected,
        Cleanup, DeletingPeer, Stopping, DeletingVdev, ResetRequired
    };
    struct StationJoin {
        JoinStage stage = JoinStage::Idle;
        uint64_t deadline = 0;
        bool peerCreateIssued = false;
        bool peerDeleteConfirmed = false;
        bool vdevDeleteConfirmed = false;
        bool deleteEchoConfirmed = false;
        bool hardwareVdevReset = false;
        bool vdevDeletedPendingRecreate = false;
        bool vdevUpAttempted = false;
        bool wpa2 = false;
        bool eapolM1Seen = false;
        bool unexpectedDisconnect = false;
        bool rekeyAwaitingSecInd = false;
        bool pendingEapolWaitingPause = false;
        bool pendingEapolIsM4 = false;
        bool handshakeAttempt = false;
        bool m2RetryDue = false;
        bool unmatchedRxTraced = false;
        bool isHt = false;
        bool isVht = false;
        bool isQos = false;
        u8 m2RetryCount = 0;
        u8 maxMcs = 0;
        u8 bwMHz = 20;
        u16 aid = 0;
        u16 apCapabilities = 0;
        u16 localHtCapInfo = 0;
        u16 localVhtMcsMap = 0xfffe;
        u16 disconnectReason = 0;
        u16 m2MsduId = 0xFFFF;
        u16 m4MsduId = 0xFFFF;
        u16 earlyM1Length = 0;
        u16 pendingEapolLength = 0;
        u16 lastM2Length = 0;
        size_t rekeyM2Length = 0;
        uint64_t m2RetryAt = 0;
        QCAJoinDiag::RetryBudget mgmtRetry;
        QCAJoinDiag::PostM3State postM3;
        QCAStationManagement::LegacyRates legacyRates;
        QCAStationManagement::HtWmmApCaps scanApCaps;
        QCAStationManagement::HtWmmApCaps assocApCaps;
        u8 vdevId = 0;
        bool abort = false;
        bool voluntaryLeave = false;
        QCARsn::Profile rsn = {};
        u8 bssid[6]{}, station[6]{}, ssid[32]{};
        u8 pmk[32]{};
        u8 lastM1Replay[8]{};
        u8 earlyM1[256]{};
        u8 pendingEapol[256]{};
        u8 lastM2[256]{};
        u8 rekeyM2[QCAWpa2::Handshake::kMessage4Size]{};
        u32 channel = 0, ssidLength = 0;
        u32 vdevPhyMode = QCAJoinDiag::kWmiPhyMode11G;
        u32 vdevChWidth = 20;
        u32 vdevCenterFreq1 = 0;
        u32 localVhtCapInfo = 0;
        u32 linkRateMbps = 54;
        u32 peerCount = 0;
        u32 peerIds[64] = {};
        IOReturn result = kIOReturnError;
    } fJoin;
    struct JoinNotifications {
        bool associatedPending = false;
        bool connectedPending = false;
        bool disconnectedPending = false;
        bool resultPending = false;
        bool resultAborted = false;
        bool unexpectedDisconnect = false;
        bool isHt = false;
        bool isVht = false;
        u8 maxMcs = 0;
        u8 bwMHz = 20;
        u16 disconnectReason = 0;
        u16 assocRsnLength = 0;
        u32 channel = 0;
        u32 ssidLength = 0;
        u32 linkRateMbps = 54;
        IOReturn resultStatus = kIOReturnError;
        u8 assocRsn[QCARsn::kMaxApIELength]{};
        u8 bssid[6]{};
        u8 ssid[32]{};
    } fJoinNotify;
    struct ScanSecurity {
        u8 bssid[6] = {};
        u8 channel = 0;
        uint64_t validUntil = 0;
        QCARsn::Status status = QCARsn::Status::Missing;
        QCARsn::Profile rsn = {};
        QCAStationManagement::HtWmmApCaps apCaps = {};
    } fScanSecurity[64];
    QCARsn::Status selectJoinRsn(const u8 *bssid, u32 channel, QCARsn::Profile &profile,
                                 const char *&source) const;
    void selectJoinApCaps(const u8 *bssid, u32 channel, QCAStationManagement::HtWmmApCaps &apCaps) const;
    void rememberScanSecurity(const u8 *frame, u32 length, u32 channel);
    QCAWpa2::Handshake fHandshake;
    QCAWpa2::Keys fWpaKeys;
    u32 fJoinAcceptedCount = 0;
    u32 fEapolM1Count = 0;
    u32 fJoinRxCount = 0;
    u16 fJoinSequence = 0;
    bool fSynchronousDelete = false;
    u32 fJoinEchoCookie = 0x4a000000;
    bool fScanStateUnconfirmed = false;
    void setJoinStage(JoinStage stage, const char *description, u32 timeoutMs = 2500);
    void cleanUpStationJoin(IOReturn status, const char *outcome);
    void transmitJoinFrame(bool association, bool isRetry = false);
    bool configureStationFirmware();
    bool handleEapolMessage1Locked(const u8 *eapol, size_t length);
    bool handleEapolMessage3Locked(const u8 *eapol, size_t length, QCAWpa2::FinishError *error = nullptr);
    bool handleGroupRekeyLocked(const u8 *eapol, size_t length);
    bool sendInstallKeyLocked(u8 keyKind, u32 cipher, u8 keyIndex, const u8 *keyBytes, const u8 *rsc6);
    bool sendEapolEthernetLocked(const u8 *eapol, size_t eapolLength, bool noEncrypt, u16 *outMsduId);
    bool sendHandshakeEapolNowLocked(const u8 *eapol, size_t eapolLength, bool isM4, const char *tracePrefix);
    bool sendOrDeferEapolLocked(const u8 *eapol, size_t eapolLength, bool isM4);
    bool startConfiguredVdevLocked();
    void appendJoinTrace(const char *token);
    bool authorizeStationPortLocked();
    void advancePostM3AuthorizationLocked();
    JoinNotifications takeJoinNotificationsLocked();
    void dispatchJoinNotifications(const JoinNotifications &notify);
    int sendVdevDown(u8 vdevId);
    void finishStoppedStationJoin(IOReturn status);
    void processJoinEvent(u32 eventId, const u8 *event, u32 length);
    void serviceStationJoin();
    void finishStationJoin(IOReturn status, bool needsReset);
#endif

    QCAPCIDevice *fPci;
    u8 fEndpoint;
    bool fRxFullReorder;
    u32 fEepromRegDomain;
    u32 fHwPhyCaps = 0;
    u32 fHwRfChains = 1;
    u32 fHwHtCaps = 0;
    u32 fHwVhtCaps = 0;
    u32 fHwVhtMcs = 0;
    u32 fTxPowerHalfDbm = 40;
    bool fActiveScanConfigured;
    IOBufferMemoryDescriptor *fMemChunks[16];
    u32 fMemReqIds[16];
    u32 fMemChunkCount;
    IOLock *fEventLock;
    u32 fScanNoChannelOverlap = 0; // Updated by serialized scan requests.
    // Protected by fEventLock alongside RX event consumption.
    u32 fNextScanId = 0xa035;
    u32 fScanId = 0;
    u32 fScanVdevId = 0;
    u32 fScanChannelCount = 0;
    uint64_t fScanDeadline = 0;
    uint64_t fScanStarted = 0;
    bool fScanAbortRequested = false;
    bool fScanCompletionPending = false;
    IOReturn fPendingScanStatus = kIOReturnSuccess;
    void recordScanDuration(uint64_t now);
    bool finishScanEvent(u32 type, u32 reason, u32 requestor, u32 scanId, u32 vdev, IOReturn &status);
    u32 fMgmtRxCount;
    u32 fScanEventCount;
    u32 fChanInfoCount;
    u32 fChanPeakRxFrames;
#if QCA_NATIVE_JOIN_TEST
    bool fBurstSupported = false;
    u32 fWmiTxPauseCount = 0;
    u32 fWmiTxPauseStops = 0;
    u32 fWmiTxPauseWakes = 0;
    u32 fWmiKeyCompleteCount = 0;
    u32 fWmiOtherEventCount = 0;
    u32 fJoinAttemptCount = 0;
    QCAJoinDiag::TxPauseState fTxPause;
    QCAJoinDiag::TraceLog<240> fFirstJoinTrace;
    QCAJoinDiag::TraceLog<180> fLastJoinTrace;
    QCAJoinDiag::TraceLog<240> fHandshakeTrace;
#endif
};

#endif /* _QCA_WMI_HPP_ */
