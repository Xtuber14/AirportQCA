// Tahoe IO80211Family V2 interface implementation.
#include "AirportQCAInterface.hpp"
#include "AirportQCA.hpp"
#include "hw/QCAScanChannels.hpp"
#include "WCL/WCL.hpp"

#define super IO80211InfraProtocol
OSDefineMetaClassAndStructors(AirportQCAInterface, IO80211InfraProtocol)

bool AirportQCAInterface::init()
{
    if (!super::init()) return false;
    fDriver = nullptr;
    fBeaconCache = nullptr;
    fNextBeaconSlot = 0;
    memset(fTargetBssid, 0, sizeof(fTargetBssid));
    fAssocActive = false;
    fLinkUp = false;
    fFirstBeaconSent = false;
    fWclBssValid = false;
    fWclAssociatedBeacons = 0;
    fWclLqmBeacons = 0;
    fWclLqmReportedBeacons = 0;
    memset(fWclBssInfo, 0, sizeof(fWclBssInfo));
    memset(fWclBeaconInfo, 0, sizeof(fWclBeaconInfo));
    return true;
}

bool AirportQCAInterface::initWithController(AirportQCA *driver)
{
    if (!driver || !super::init()) return false;

    fDriver = driver;
    fBeaconCache = static_cast<CachedBeacon *>(IOMalloc(sizeof(CachedBeacon) * 16));
    if (fBeaconCache) memset(fBeaconCache, 0, sizeof(CachedBeacon) * 16);

    IOEthernetAddress address = {};
    if (driver->getHardwareAddress(&address) != kIOReturnSuccess) {
        if (fBeaconCache) {
            IOFree(fBeaconCache, sizeof(CachedBeacon) * 16);
            fBeaconCache = nullptr;
        }
        fDriver = nullptr;
        return false;
    }

    fPermanentAddress = address;
    if (!IO80211SkywalkInterface::init(driver, reinterpret_cast<ether_addr *>(&address))) {
        if (fBeaconCache) {
            IOFree(fBeaconCache, sizeof(CachedBeacon) * 16);
            fBeaconCache = nullptr;
        }
        fDriver = nullptr;
        return false;
    }

    return true;
}

void AirportQCAInterface::free()
{
    if (fBeaconCache) {
        IOFree(fBeaconCache, sizeof(CachedBeacon) * 16);
        fBeaconCache = nullptr;
    }
    fDriver = nullptr;
    super::free();
}

IOReturn AirportQCAInterface::setPowerState(unsigned long ordinal, IOService *whatDevice)
{
    // Tahoe attaches the Skywalk interface to the PCI power tree.
    if (fDriver && ordinal == kQCAPowerStateOff) {
        fDriver->handlePowerState(ordinal, this);
    }
    const IOReturn result = super::setPowerState(ordinal, whatDevice);
    if (fDriver && ordinal == kQCAPowerStateOn) {
        fDriver->handlePowerState(ordinal, this);
    }
    return result;
}

IOReturn AirportQCAInterface::setMacAddress(mloAddrArray &addresses)
{
    return fDriver ? fDriver->setHardwareAddress(&addresses, sizeof(ether_addr)) : kIOReturnNotReady;
}

IOReturn AirportQCAInterface::getHW_ADDR(apple80211_hw_mac_address *data)
{
    if (!data) return kIOReturnBadArgument;
    if (!fDriver) return kIOReturnNotReady;
    AirportWCL::HardwareAddress value;
    if (!AirportWCL::copyHardwareAddress(fPermanentAddress.bytes, value)) return kIOReturnNotReady;
    memcpy(data, &value, sizeof(value));
    return kIOReturnSuccess;
}

IOReturn AirportQCAInterface::getWCL_CHANNELS_INFO(apple80211ChannelInfo *data)
{
    if (!data) return kIOReturnBadArgument;
    auto *info = reinterpret_cast<AirportWCL::ChannelInfo *>(data);
    bzero(info, sizeof(*info));
    for (uint8_t channel : QCAScanChannels::kAdvertisedChannels) {
        auto &entry = info->channels[info->count++];
        entry.channel = channel;
        entry.channelSpec = static_cast<uint16_t>(channel | (channel > 14 ? 0xd000 : 0x1000));
    }
    if (fDriver) {
        apple80211_country_code_data cc = {};
        if (fDriver->getCOUNTRY_CODE(this, &cc) == kIOReturnSuccess) {
            memcpy(info->country, cc.cc, sizeof(info->country));
        }
    }
    return kIOReturnSuccess;
}

IOReturn AirportQCAInterface::getCHANNELS_INFO(apple80211_channels_info *data)
{
    if (!data) return kIOReturnBadArgument;
    auto *info = reinterpret_cast<AirportWCL::NativeChannelInfo *>(data);
    bzero(info, sizeof(*info));
    for (uint8_t ch : QCAScanChannels::kAdvertisedChannels) {
        const bool fiveGHz = QCAScanChannels::is5GHzChannel(ch);
        const bool dfs = QCAScanChannels::isDfsChannel5G(ch);
        AirportWCL::appendChannel(*info, ch, fiveGHz, dfs, dfs, fiveGHz,
                                  fiveGHz && QCAScanChannels::vht80CenterChannel(ch) != 0);
    }
    if (fDriver) {
        apple80211_country_code_data cc = {};
        if (fDriver->getCOUNTRY_CODE(this, &cc) == kIOReturnSuccess) {
            memcpy(info->country, cc.cc, sizeof(info->country));
        }
    }
    return kIOReturnSuccess;
}

IOReturn AirportQCAInterface::getWCL_LOW_LATENCY_INFO(apple80211_low_latency_info *data)
{
    if (!data) return kIOReturnBadArgument;
    bzero(data, 4);
    return kIOReturnSuccess;
}

IOReturn AirportQCAInterface::setCLEAR_PMKSA_CACHE(void *)
{
    return kIOReturnSuccess;
}

IOReturn AirportQCAInterface::setWCL_SCAN_ABORT(void *)
{
    return fDriver ? fDriver->abortScan() : kIOReturnNotReady;
}

IOReturn AirportQCAInterface::setWCL_UPDATE_FAST_LANE(apple80211_fastlane *data)
{
    return data ? kIOReturnSuccess : kIOReturnBadArgument;
}

IOReturn AirportQCAInterface::setWCL_LINK_UP_DONE(void *)
{
    return kIOReturnSuccess;
}

IOReturn AirportQCAInterface::getBEACON_INFO(apple80211_beacon_info_t *data)
{
    if (!data || !fWclBssValid || !fWclAssociatedBeacons)
        return kIOReturnNotReady;
    memcpy(data, fWclBeaconInfo, sizeof(fWclBeaconInfo));
    return kIOReturnSuccess;
}

IOReturn AirportQCAInterface::getWCL_BSS_INFO(apple80211_beacon_msg *data)
{
    if (!data || !fWclBssValid)
        return kIOReturnNotReady;
    memcpy(data, fWclBssInfo, sizeof(fWclBssInfo));
    return kIOReturnSuccess;
}

IOReturn AirportQCAInterface::getWCL_EXTENDED_BSS_INFO(apple80211_extended_bss_info *data)
{
    return fDriver ? fDriver->copyExtendedBssInfo(data, 0x214) : kIOReturnNotReady;
}

IOReturn AirportQCAInterface::getWCL_TRAFFIC_COUNTERS(apple80211_wcl_traffic_counters *data)
{
    if (!data) return kIOReturnBadArgument;
    if (!fDriver) return kIOReturnNotReady;
    uint64_t timestamp = 0;
    absolutetime_to_nanoseconds(mach_absolute_time(), &timestamp);
    const auto counters = AirportWCL::makeTrafficCounters(
        fDriver->txTrafficCounters(), fDriver->rxTrafficCounters(), timestamp);
    memcpy(data, &counters, sizeof(counters));
    return kIOReturnSuccess;
}

IOReturn AirportQCAInterface::getMCS(apple80211_mcs_data *data)
{
    if (!data) return kIOReturnBadArgument;
    memset(data, 0, sizeof(*data));
    data->version = APPLE80211_VERSION;
#if QCA_NATIVE_JOIN_TEST
    if (fDriver && fDriver->isLinkActive() && fDriver->linkIsHt() && !fDriver->linkIsVht()) {
        data->index = fDriver->linkMaxMcs();
    }
#endif
    return kIOReturnSuccess;
}

IOReturn AirportQCAInterface::getMCS_VHT(apple80211_mcs_vht_data *data)
{
    if (!data) return kIOReturnBadArgument;
    memset(data, 0, sizeof(*data));
    data->version = APPLE80211_VERSION;
    data->nss = 1;
#if QCA_NATIVE_JOIN_TEST
    if (fDriver && fDriver->isLinkActive()) {
        if (fDriver->linkIsVht()) data->index = fDriver->linkMaxMcs();
        data->bw = fDriver->linkBwMHz();
    } else {
        data->bw = 20;
    }
#else
    data->bw = 20;
#endif
    return kIOReturnSuccess;
}

void AirportQCAInterface::recordBeacon(const uint8_t *bssid, const uint8_t *frame, size_t frameLength,
                                       const uint8_t *metadata, size_t metadataLength)
{
    if (!bssid || !frame || !metadata || frameLength < 36 || frameLength > sizeof(fBeaconCache[0].frame) ||
        metadataLength > sizeof(fWclBssInfo))
        return;

    if (fBeaconCache) {
        CachedBeacon *slot = nullptr;
        for (size_t i = 0; i < 16; ++i) {
            if (fBeaconCache[i].valid && memcmp(fBeaconCache[i].bssid, bssid, 6) == 0) {
                slot = &fBeaconCache[i];
                break;
            }
        }
        if (!slot) {
            slot = &fBeaconCache[fNextBeaconSlot];
            fNextBeaconSlot = (fNextBeaconSlot + 1) & 15;
        }
        memcpy(slot->bssid, bssid, 6);
        slot->frameLength = static_cast<uint32_t>(frameLength);
        slot->metadataLength = metadataLength;
        memcpy(slot->frame, frame, frameLength);
        memcpy(slot->metadata, metadata, metadataLength);
        slot->valid = true;
    }

    if ((fAssocActive || fLinkUp) && memcmp(bssid, fTargetBssid, 6) == 0) {
        bzero(fWclBssInfo, sizeof(fWclBssInfo));
        memcpy(fWclBssInfo, metadata, metadataLength);
        fWclBssValid = true;

        const uint32_t length32 = static_cast<uint32_t>(frameLength);
        bzero(fWclBeaconInfo, sizeof(fWclBeaconInfo));
        memcpy(fWclBeaconInfo, &length32, sizeof(length32));
        memcpy(fWclBeaconInfo + 4, frame, frameLength);
        ++fWclAssociatedBeacons;
        ++fWclLqmBeacons;
        if (fLinkUp && fDriver && (fWclLqmBeacons % 8 == 0)) {
            AirportWCL::LqmBeaconUpdate update;
            if (AirportWCL::makeBeaconUpdate(fWclLqmBeacons - fWclLqmReportedBeacons, update)) {
                fDriver->postMessage(this, AirportWCL::LqmUpdate, &update, sizeof(update), true);
                fWclLqmReportedBeacons = fWclLqmBeacons;
            }
        }
    }
}

void AirportQCAInterface::onAssocComplete(const uint8_t *bssid, uint16_t status, uint16_t reason)
{
    if (!fDriver || !bssid) return;
    memcpy(fTargetBssid, bssid, 6);
    fAssocActive = status == 0;
    fFirstBeaconSent = false;
    fWclAssociatedBeacons = 0;
    fWclLqmBeacons = 0;
    fWclLqmReportedBeacons = 0;
    fWclBssValid = false;

    if (fAssocActive && fBeaconCache) {
        for (size_t i = 0; i < 16; ++i) {
            if (fBeaconCache[i].valid && memcmp(fBeaconCache[i].bssid, bssid, 6) == 0) {
                bzero(fWclBssInfo, sizeof(fWclBssInfo));
                memcpy(fWclBssInfo, fBeaconCache[i].metadata, fBeaconCache[i].metadataLength);
                fWclBssValid = true;
                const uint32_t len32 = fBeaconCache[i].frameLength;
                bzero(fWclBeaconInfo, sizeof(fWclBeaconInfo));
                memcpy(fWclBeaconInfo, &len32, sizeof(len32));
                memcpy(fWclBeaconInfo + 4, fBeaconCache[i].frame, fBeaconCache[i].frameLength);
                fWclAssociatedBeacons = 1;
                fDriver->postMessage(this, AirportWCL::ScanResult, fBeaconCache[i].metadata,
                                     fBeaconCache[i].metadataLength, true);
                break;
            }
        }
    }

    AirportWCL::AssociationEvent ev = {};
    ev.status = status;
    ev.reason = reason;
    memcpy(ev.bssid, bssid, 6);
    ev.driverStatus = status ? kIOReturnError : kIOReturnSuccess;
    fDriver->postMessage(this, AirportWCL::AssocComplete, &ev, sizeof(ev), true);
}

void AirportQCAInterface::onConnectComplete(const uint8_t *bssid, const uint8_t *ssid, uint32_t ssidLength,
                                            uint32_t channel, int32_t rssi)
{
    if (!fDriver || !bssid) return;
    memcpy(fTargetBssid, bssid, 6);
    fAssocActive = true;
    fLinkUp = true;

    if (!fWclBssValid) {
        AirportWCL::BeaconMetadata meta = {};
        meta.channel = static_cast<uint8_t>(channel);
        meta.channelSpec = static_cast<uint16_t>(channel | (channel > 14 ? 0xd000 : 0x1000));
        memcpy(meta.bssid, bssid, 6);
        meta.ssidLength = static_cast<uint8_t>(ssidLength <= sizeof(meta.ssid) ? ssidLength : sizeof(meta.ssid));
        if (ssid && meta.ssidLength) memcpy(meta.ssid, ssid, meta.ssidLength);
        meta.noise = -95;
        meta.rssi = rssi;
        meta.snr = static_cast<int16_t>(rssi > -95 ? rssi + 95 : 1);
        meta.interval = 100;
        meta.capability = 0x0401;
        meta.flags = AirportWCL::SSIDPresent | AirportWCL::RSSIValid;
        bzero(fWclBssInfo, sizeof(fWclBssInfo));
        memcpy(fWclBssInfo, &meta, sizeof(meta));
        fWclBssValid = true;
        fDriver->postMessage(this, AirportWCL::ScanResult, &meta, sizeof(meta), true);
    }

    AirportWCL::LinkStatusEvent link = {};
    memcpy(link.bssid, bssid, sizeof(link.bssid));
    link.up = 1;
    link.reason = 255;
    fDriver->postMessage(this, AirportWCL::LinkStatus, &link, sizeof(link), true);

    if (!fFirstBeaconSent) {
        fFirstBeaconSent = true;
        AirportWCL::FirstBeaconEvent fb = {};
        memcpy(fb.peer.bssid, bssid, 6);
        fDriver->postMessage(this, AirportWCL::FirstBeacon, &fb, sizeof(fb), true);
    }

    AirportWCL::ConnectionEvent conn = {};
    conn.status = 0;
    conn.reason = 0;
    memcpy(conn.peers[0].bssid, bssid, 6);
    conn.peers[0].driverStatus = kIOReturnSuccess;
    fDriver->postMessage(this, AirportWCL::ConnectComplete, &conn, sizeof(conn), true);
}

IOReturn AirportQCAInterface::onDisconnect(const uint8_t *bssid, uint16_t reason, bool unexpected,
                                           IOReturn driverStatus, bool aborted)
{
    if (!fDriver) return kIOReturnNotReady;
    const bool wasUp = fLinkUp;
    fLinkUp = false;
    fAssocActive = false;
    fFirstBeaconSent = false;
    fWclBssValid = false;
    fWclAssociatedBeacons = 0;

    if (wasUp) {
        AirportWCL::LinkStatusEvent link = {};
        if (bssid) memcpy(link.bssid, bssid, sizeof(link.bssid));
        link.up = 0;
        link.reason = 255;
        fDriver->postMessage(this, AirportWCL::LinkStatus, &link, sizeof(link), true);
        if (unexpected) {
            AirportWCL::DeauthEvent deauth = {};
            deauth.reason = reason;
            deauth.driverStatus = driverStatus;
            if (bssid) memcpy(deauth.bssid, bssid, 6);
            fDriver->postMessage(this, AirportWCL::Deauth, &deauth, sizeof(deauth), true);
        }
        return kIOReturnSuccess;
    }

    if (aborted && driverStatus == kIOReturnAborted) {
        return fDriver->postMessage(this, AirportWCL::JoinAbortComplete, nullptr, 0, true);
    }

    AirportWCL::ConnectionEvent conn = {};
    conn.status = 1;
    conn.reason = reason;
    if (bssid) memcpy(conn.peers[0].bssid, bssid, 6);
    conn.peers[0].driverStatus = driverStatus;
    return fDriver->postMessage(this, AirportWCL::ConnectComplete, &conn, sizeof(conn), true);
}

#define QCA_GET(name, type, cmd) \
IOReturn AirportQCAInterface::name(type *data) \
{ return fDriver ? fDriver->dispatchApple80211Request(SIOCGA80211, cmd, data) : kIOReturnNotReady; }
#define QCA_SET(name, type, cmd) \
IOReturn AirportQCAInterface::name(type *data) \
{ return fDriver ? fDriver->dispatchApple80211Request(SIOCSA80211, cmd, data) : kIOReturnNotReady; }
QCA_GET(getCHANNEL, apple80211_channel_data, APPLE80211_IOC_CHANNEL)
QCA_GET(getPOWERSAVE, apple80211_powersave_data, APPLE80211_IOC_POWERSAVE)
QCA_GET(getTXPOWER, apple80211_txpower_data, APPLE80211_IOC_TXPOWER)
QCA_GET(getRATE, apple80211_rate_data, APPLE80211_IOC_RATE)
QCA_GET(getOP_MODE, apple80211_opmode_data, APPLE80211_IOC_OP_MODE)
QCA_GET(getRSSI, apple80211_rssi_data, APPLE80211_IOC_RSSI)
QCA_GET(getSUPPORTED_CHANNELS, apple80211_sup_channel_data, APPLE80211_IOC_SUPPORTED_CHANNELS)
QCA_SET(setCIPHER_KEY, apple80211_key, APPLE80211_IOC_CIPHER_KEY)
QCA_SET(setCHANNEL, apple80211_channel_data, APPLE80211_IOC_CHANNEL)

IOReturn AirportQCAInterface::setWCL_SCAN_REQ(apple80211ScanRequest *request)
{
    AirportWCL::ScanRequest decoded;
    if (!AirportWCL::decodeScan(request, 0x1550, decoded)) return kIOReturnBadArgument;
    return fDriver ? fDriver->requestScan(decoded.channelCount ? decoded.channels : nullptr) : kIOReturnNotReady;
}

IOReturn AirportQCAInterface::setWCL_LEAVE_NETWORK(apple80211_leave_network *)
{
    return fDriver ? fDriver->dispatchApple80211Request(SIOCSA80211, APPLE80211_IOC_DISASSOCIATE, nullptr) : kIOReturnNotReady;
}

IOReturn AirportQCAInterface::setWCL_JOIN_ABORT(apple80211_wcl_abort_join *)
{
#if QCA_NATIVE_JOIN_TEST
    return fDriver ? fDriver->abortStationJoin() : kIOReturnNotReady;
#else
    return kIOReturnUnsupported;
#endif
}

IOReturn AirportQCAInterface::setWCL_ASSOCIATE(apple80211AssocCandidates *request)
{
    AirportWCL::JoinRequest decoded;
    if (!AirportWCL::decodeJoin(request, 0x2cc, decoded)) {
#if QCA_NATIVE_JOIN_TEST
        setProperty("QCAJoinRequest", "invalid-candidate-layout");
#endif
        return kIOReturnBadArgument;
    }
    if (!fDriver) {
        bzero(decoded.key, sizeof(decoded.key));
        return kIOReturnNotReady;
    }
    if (AirportWCL::classifyLegacyAuth(decoded) == AirportWCL::LegacyAuth::Invalid) {
        bzero(decoded.key, sizeof(decoded.key));
#if QCA_NATIVE_JOIN_TEST
        setProperty("QCAJoinRequest", "unsupported-authentication");
#endif
        return kIOReturnUnsupported;
    }

    const UInt32 candidateChannel = decoded.channelSpec & 0x00ff;
    const UInt16 band = decoded.channelSpec & 0xf000;
    if (candidateChannel &&
        ((band != 0x1000 && band != 0xd000) ||
         (band == 0x1000 && candidateChannel > 14) ||
         (band == 0xd000 && (candidateChannel <= 14 || candidateChannel > 196)))) {
        bzero(decoded.key, sizeof(decoded.key));
        return kIOReturnBadArgument;
    }

    apple80211_assoc_data association = {};
    association.version = APPLE80211_VERSION;
    association.ad_mode = APPLE80211_M_STA;
    association.ad_auth_lower = static_cast<uint16_t>(decoded.lowerAuth);
    association.ad_auth_upper = static_cast<uint16_t>(decoded.upperAuth);
    association.ad_ssid_len = decoded.ssidLength;
    memcpy(association.ad_ssid, decoded.ssid, decoded.ssidLength);
    memcpy(association.ad_bssid.octet, decoded.bssid, sizeof(decoded.bssid));
    association.ad_key.version = APPLE80211_VERSION;
    association.ad_key.key_len = decoded.keyLength;
    association.ad_key.key_cipher_type = decoded.keyCipher;
    association.ad_key.key_index = decoded.keyIndex;
    if (decoded.keyLength && decoded.keyLength <= sizeof(association.ad_key.key)) {
        memcpy(association.ad_key.key, decoded.key, decoded.keyLength);
    }
    bzero(decoded.key, sizeof(decoded.key));
#if QCA_NATIVE_JOIN_TEST
    setProperty("QCAJoinRequest", "decoded");
#endif
    association.ad_rsn_ie_len = decoded.rsnLength;
    memcpy(association.ad_rsn_ie, decoded.rsn, decoded.rsnLength);
    const IOReturn result = fDriver->dispatchApple80211Request(SIOCSA80211, APPLE80211_IOC_ASSOCIATE,
                                                               &association, candidateChannel);
    bzero(association.ad_key.key, sizeof(association.ad_key.key));
    return result;
}
