#include <cassert>
#include <cstdio>
#include <cstring>
#include <CommonCrypto/CommonHMAC.h>
#include <CommonCrypto/CommonSymmetricKeywrap.h>
#include "QCAWpa2.hpp"
#include "QCAScanChannels.hpp"
#include "QCAJoinDiag.hpp"
#include "QCAStationManagement.hpp"
#include "QCARfc3394Unwrap.hpp"
#include "transcript.hpp"

static bool sign(void *, const uint8_t *key, size_t keyLength, const uint8_t *bytes,
                 size_t length, uint8_t *digest)
{
    CCHmac(kCCHmacAlgSHA1, key, keyLength, bytes, length, digest);
    return true;
}

static bool unwrap(void *, const uint8_t *key, const uint8_t *bytes, size_t length,
                   uint8_t *plaintext, size_t plaintextSize)
{
    const uint8_t iv[] = {0xa6, 0xa6, 0xa6, 0xa6, 0xa6, 0xa6, 0xa6, 0xa6};
    const size_t expected = plaintextSize;
    uint8_t ccPlain[512] = {};
    size_t ccLen = expected;
    const bool ccOk = CCSymmetricKeyUnwrap(kCCWRAPAES, iv, sizeof(iv), key, 16, bytes, length,
                                           ccPlain, &ccLen) == 0 && ccLen == expected;
    const bool rfcOk = QCARfc3394Unwrap::unwrapAes128(key, bytes, length, plaintext, expected);
    assert(ccOk == rfcOk);
    if (ccOk) assert(memcmp(ccPlain, plaintext, expected) == 0);
    return rfcOk;
}

int main()
{
    QCARsn::Profile profile;
    assert(QCARsn::selectWpa2Personal(rsn, sizeof(rsn), profile) == QCARsn::Status::Selected);
    const QCAWpa2::Crypto crypto = {nullptr, sign, unwrap};
    QCAWpa2::Handshake exchange;
    QCAWpa2::Keys keys;
    uint8_t msg2[QCAWpa2::Handshake::kMessage2Size], msg4[QCAWpa2::Handshake::kMessage4Size];
    size_t msg2Length = 0, msg4Length = 0;

    assert(exchange.begin(crypto, pmk, station, ap, profile, snonce,
                          m1, sizeof(m1), msg2, sizeof(msg2), msg2Length));
    assert(msg2Length == sizeof(m2) && memcmp(msg2, m2, sizeof(m2)) == 0);

    uint8_t altered[sizeof(m3)];
    memcpy(altered, m3, sizeof(m3));
    altered[81] ^= 1;
    assert(!exchange.finish(crypto, altered, sizeof(altered), keys, msg4, sizeof(msg4), msg4Length));
    assert(msg4Length == 0 && keys.groupIndex == 0);

    // An authentic MIC alone cannot make corrupt wrapped key data valid.
    memcpy(altered, m3, sizeof(m3));
    altered[99] ^= 1;
    memset(altered + 81, 0, 16);
    uint8_t digest[20];
    assert(sign(nullptr, ptk, 16, altered, sizeof(altered), digest));
    memcpy(altered + 81, digest, 16);
    assert(!exchange.finish(crypto, altered, sizeof(altered), keys, msg4, sizeof(msg4), msg4Length));
    assert(msg4Length == 0 && keys.groupIndex == 0);

    // A replay counter unchanged from M1 is rejected even with a valid MIC.
    memcpy(altered, m3, sizeof(m3));
    altered[16] = m1[16];
    memset(altered + 81, 0, 16);
    assert(sign(nullptr, ptk, 16, altered, sizeof(altered), digest));
    memcpy(altered + 81, digest, 16);
    assert(!exchange.finish(crypto, altered, sizeof(altered), keys, msg4, sizeof(msg4), msg4Length));

    uint8_t ethernet[14 + sizeof(m3) + 2] = {};
    memcpy(ethernet, station, 6);
    memcpy(ethernet + 6, ap, 6);
    ethernet[12] = 0x88;
    ethernet[13] = 0x8e;
    memcpy(ethernet + 14, m3, sizeof(m3));
    QCAEapolM1::KeyFrameView keyFrame;
    const auto ethernetFormat = QCAEapolM1::LinkFormat::Ethernet;
    assert(!QCAEapolM1::readKeyFrame(ethernet, sizeof(ethernet), ethernetFormat, ap, station, keyFrame));
    ethernet[sizeof(ethernet) - 1] = 1;
    assert(!QCAEapolM1::readKeyFrame(ethernet, sizeof(ethernet), ethernetFormat, station, ap, keyFrame));
    ethernet[sizeof(ethernet) - 1] = 0;
    assert(QCAEapolM1::readKeyFrame(ethernet, sizeof(ethernet), ethernetFormat, station, ap, keyFrame));
    assert(keyFrame.length == sizeof(m3));

    uint8_t native[32 + sizeof(m3)] = {};
    constexpr uint8_t snap[] = {0xaa, 0xaa, 3, 0, 0, 0, 0x88, 0x8e};
    native[0] = 0x08;
    native[1] = 0x02;
    memcpy(native + 4, station, 6);
    memcpy(native + 10, ap, 6);
    memcpy(native + 16, ap, 6);
    memcpy(native + 24, snap, sizeof(snap));
    memcpy(native + 32, m3, sizeof(m3));
    const auto nativeFormat = QCAEapolM1::LinkFormat::NativeWifi;
    assert(QCAEapolM1::readKeyFrame(native, sizeof(native), nativeFormat, station, ap, keyFrame));
    assert(keyFrame.length == sizeof(m3) && keyFrame.bytes == native + 32);
    native[1] |= 0x40;
    assert(!QCAEapolM1::readKeyFrame(native, sizeof(native), nativeFormat, station, ap, keyFrame));
    native[1] &= ~0x40;
    assert(QCAEapolM1::readKeyFrame(native, sizeof(native), nativeFormat, station, ap, keyFrame));
    assert(exchange.finish(crypto, keyFrame.bytes, keyFrame.length, keys, msg4, sizeof(msg4), msg4Length));
    assert(msg4Length == sizeof(m4) && memcmp(msg4, m4, sizeof(m4)) == 0);
    assert(memcmp(keys.pairwise, ptk + 32, 16) == 0 && memcmp(keys.group, gtk, 16) == 0);
    assert(keys.groupIndex == 1 && keys.groupRsc[0] == 1 && keys.groupRsc[5] == 6);
    assert(!exchange.finish(crypto, m3, sizeof(m3), keys, msg4, sizeof(msg4), msg4Length));

    // The beacon can advertise more suites than the station negotiates.
    // An otherwise valid M3 with the normalized station IE is then rejected.
    const uint8_t transitionRsn[] = {
        48, 24, 1, 0, 0, 15, 172, 4, 1, 0, 0, 15, 172, 4,
        2, 0, 0, 15, 172, 2, 0, 15, 172, 8, 0, 0
    };
    assert(QCARsn::selectWpa2PersonalFromElements(transitionRsn, sizeof(transitionRsn), profile)
           == QCARsn::Status::Selected);
    assert(profile.apIELength == sizeof(transitionRsn) &&
           memcmp(profile.apIE, transitionRsn, sizeof(transitionRsn)) == 0 &&
           memcmp(profile.associationIE, rsn, sizeof(rsn)) == 0);
    exchange.clear();
    keys.clear();
    assert(exchange.begin(crypto, pmk, station, ap, profile, snonce,
                          m1, sizeof(m1), msg2, sizeof(msg2), msg2Length));
    assert(msg2Length == sizeof(m2) && memcmp(msg2, m2, sizeof(m2)) == 0);
    QCAWpa2::FinishError err = QCAWpa2::FinishError::None;
    assert(!exchange.finish(crypto, m3, sizeof(m3), keys, msg4, sizeof(msg4), msg4Length, &err));
    assert(err == QCAWpa2::FinishError::RsnMismatch &&
           strcmp(QCAWpa2::finishErrorCode(err), "rsn") == 0);
    assert(!keys.groupIndex && !msg4Length);

    // WPA2-PSK with TKIP group cipher: 32-byte GTK KDE unwraps and swaps Auth-Tx/Rx MICs
    // into STA Tx-MIC (+16) and STA Rx-MIC (+24).
    const uint8_t tkipRsn[] = {
        48, 20, 1, 0, 0, 15, 172, 2, 1, 0, 0, 15, 172, 4, 1, 0, 0, 15, 172, 2, 0, 0
    };
    QCARsn::Profile tkipProfile;
    assert(QCARsn::selectWpa2Personal(tkipRsn, sizeof(tkipRsn), tkipProfile) == QCARsn::Status::Selected);
    assert(tkipProfile.groupCipher == QCARsn::kTkip);
    exchange.clear();
    keys.clear();
    assert(exchange.begin(crypto, pmk, station, ap, tkipProfile, snonce,
                          m1, sizeof(m1), msg2, sizeof(msg2), msg2Length));

    uint8_t kdeTkip[32];
    for (size_t i = 0; i < 32; ++i) kdeTkip[i] = static_cast<uint8_t>(0xa0 + i);
    uint8_t plainM3[sizeof(tkipRsn) + 40 + 2] = {};
    memcpy(plainM3, tkipRsn, sizeof(tkipRsn));
    size_t off = sizeof(tkipRsn);
    plainM3[off++] = 221;
    plainM3[off++] = 38;
    plainM3[off++] = 0; plainM3[off++] = 0x0f; plainM3[off++] = 0xac; plainM3[off++] = 1;
    plainM3[off++] = 2; // key index 2
    plainM3[off++] = 0;
    memcpy(plainM3 + off, kdeTkip, 32);
    off += 32;
    plainM3[off++] = 221;
    const size_t padLen = (off + 7) & ~size_t(7);
    const uint8_t wrapIv[] = {0xa6, 0xa6, 0xa6, 0xa6, 0xa6, 0xa6, 0xa6, 0xa6};
    uint8_t wrapped[96] = {};
    size_t wrappedLen = sizeof(wrapped);
    assert(CCSymmetricKeyWrap(kCCWRAPAES, wrapIv, sizeof(wrapIv), ptk + 16, 16,
                              plainM3, padLen, wrapped, &wrappedLen) == 0);
    uint8_t tkipM3[99 + 96] = {};
    memcpy(tkipM3, m3, 99);
    QCAWpa2::detail::writeBE16(tkipM3 + 2, static_cast<uint16_t>(95 + wrappedLen));
    QCAWpa2::detail::writeBE16(tkipM3 + 97, static_cast<uint16_t>(wrappedLen));
    memcpy(tkipM3 + 99, wrapped, wrappedLen);
    memset(tkipM3 + 81, 0, 16);
    assert(sign(nullptr, ptk, 16, tkipM3, 99 + wrappedLen, digest));
    memcpy(tkipM3 + 81, digest, 16);

    assert(exchange.finish(crypto, tkipM3, 99 + wrappedLen, keys, msg4, sizeof(msg4), msg4Length));
    assert(keys.groupCipher == QCARsn::kTkip && keys.groupLength == 32 && keys.groupIndex == 2);
    assert(memcmp(keys.group, kdeTkip, 16) == 0);
    assert(memcmp(keys.group + 16, kdeTkip + 24, 8) == 0); // STA Tx MIC
    assert(memcmp(keys.group + 24, kdeTkip + 16, 8) == 0); // STA Rx MIC

    // Group Key Handshake rekey updates GTK and builds Group M2 with valid MIC.
    uint8_t kdeTkipNext[32];
    for (size_t i = 0; i < 32; ++i) kdeTkipNext[i] = static_cast<uint8_t>(0x50 + i);
    uint8_t rekeyPlain[40] = {221, 38, 0, 0x0f, 0xac, 1, 1, 0};
    memcpy(rekeyPlain + 8, kdeTkipNext, 32);
    size_t rekeyWrapLen = sizeof(wrapped);
    assert(CCSymmetricKeyWrap(kCCWRAPAES, wrapIv, sizeof(wrapIv), keys.kek, 16,
                              rekeyPlain, sizeof(rekeyPlain), wrapped, &rekeyWrapLen) == 0);
    uint8_t rekeyM1[99 + 48] = {};
    rekeyM1[0] = 2; rekeyM1[1] = 3;
    QCAWpa2::detail::writeBE16(rekeyM1 + 2, static_cast<uint16_t>(95 + rekeyWrapLen));
    rekeyM1[4] = 2;
    QCAWpa2::detail::writeBE16(rekeyM1 + 5, 0x1382);
    QCAWpa2::detail::writeBE16(rekeyM1 + 7, 16);
    memcpy(rekeyM1 + 9, keys.replay, 8);
    rekeyM1[16] += 1;
    rekeyM1[65] = 0x22;
    QCAWpa2::detail::writeBE16(rekeyM1 + 97, static_cast<uint16_t>(rekeyWrapLen));
    memcpy(rekeyM1 + 99, wrapped, rekeyWrapLen);
    assert(sign(nullptr, keys.kck, 16, rekeyM1, 99 + rekeyWrapLen, digest));
    memcpy(rekeyM1 + 81, digest, 16);

    uint8_t groupM2[QCAWpa2::Handshake::kMessage4Size] = {};
    size_t groupM2Len = 0;
    assert(QCAWpa2::Handshake::processGroupRekey(crypto, rekeyM1, 99 + rekeyWrapLen, keys,
                                                 groupM2, sizeof(groupM2), groupM2Len));
    assert(groupM2Len == QCAWpa2::Handshake::kMessage4Size);
    assert(keys.groupIndex == 1 && keys.groupRsc[0] == 0x22);
    assert(memcmp(keys.group, kdeTkipNext, 16) == 0);
    assert(memcmp(keys.group + 16, kdeTkipNext + 24, 8) == 0);
    assert(memcmp(keys.group + 24, kdeTkipNext + 16, 8) == 0);

    // IE channel extraction prefers valid DS Param IE (3), falls back to HT Operation IE (61).
    uint8_t dsAndRsnIes[16 + sizeof(rsn)] = {
        0, 4, 't', 'e', 's', 't', // SSID
        3, 1, 11,                 // DS Param Set ch 11
    };
    memcpy(dsAndRsnIes + 9, rsn, sizeof(rsn));
    assert(QCARsn::extractChannel2GFromElements(dsAndRsnIes, 9 + sizeof(rsn)) == 11);
    QCARsn::Profile beaconProfile = {};
    assert(QCARsn::selectWpa2PersonalFromElements(dsAndRsnIes, 9 + sizeof(rsn), beaconProfile) ==
           QCARsn::Status::Selected);

    const uint8_t htBeforeDsIes[] = {
        61, 3, 11, 0, 0, // HT Operation primary channel 11
        3, 1, 6,         // DS Param Set ch 6 takes precedence
    };
    assert(QCARsn::extractChannel2GFromElements(htBeforeDsIes, sizeof(htBeforeDsIes)) == 6);

    const uint8_t htOnlyIes[] = {61, 2, 1, 0};
    assert(QCARsn::extractChannel2GFromElements(htOnlyIes, sizeof(htOnlyIes)) == 1);

    const uint8_t outOfRangeChannelIes[] = {3, 1, 36, 61, 1, 12};
    assert(QCARsn::extractChannel2GFromElements(outOfRangeChannelIes, sizeof(outOfRangeChannelIes)) == 0);

    const uint8_t malformedIes[] = {3, 1, 11, 48, 20, 1, 0};
    assert(QCARsn::extractChannel2GFromElements(malformedIes, sizeof(malformedIes)) == 0);
    assert(QCARsn::selectWpa2PersonalFromElements(malformedIes, sizeof(malformedIes), beaconProfile) ==
           QCARsn::Status::Malformed);

    // Join diagnostic TX pause bitmask, token builder, and bounded trace log.
    QCAJoinDiag::TxPauseState pauseState;
    assert(!pauseState.isPaused(0) && !pauseState.isPaused(1));
    pauseState.applyEvent(0, 1U << 0); // STOP vdev 0
    assert(pauseState.isPaused(0) && !pauseState.isPaused(1));
    pauseState.applyEvent(0, 1U << 1); // STOP vdev 1
    assert(pauseState.isPaused(0) && pauseState.isPaused(1));
    pauseState.applyEvent(1, 1U << 0); // WAKE vdev 0
    assert(!pauseState.isPaused(0) && pauseState.isPaused(1));
    pauseState.clearVdev(1);
    assert(!pauseState.isPaused(1));

    QCAJoinDiag::Token<16> tok;
    tok.ch('A').dec(2).str("mt").hex(0x103).ch('=').dec(2);
    assert(strcmp(tok.text, "A2mt103=2") == 0);

    QCAJoinDiag::TraceLog<10> log;
    log.append("abc");
    assert(strcmp(log.text, "abc") == 0 && !log.overflowed);
    log.append("def");
    assert(strcmp(log.text, "abc def") == 0 && !log.overflowed);
    log.append("xyz");
    assert(strcmp(log.text, "abc def+") == 0 && log.overflowed);
    log.append("more");
    assert(strcmp(log.text, "abc def+") == 0);
    QCAJoinDiag::TraceLog<16> copyLog;
    copyLog.assign(log);
    assert(strcmp(copyLog.text, "abc def+") == 0 && copyLog.overflowed);
    QCAJoinDiag::TraceLog<6> smallLog;
    smallLog.assign(log);
    assert(strcmp(smallLog.text, "abc +") == 0 && smallLog.overflowed);
    log.reset();
    assert(log.text[0] == '\0' && !log.overflowed);

    // Retry budget gating for management frames and TX failure acceleration.
    QCAJoinDiag::RetryBudget retry;
    assert(!retry.shouldRetry(100, false, false));
    retry.start(500, 3);
    assert(retry.attempts == 1);
    assert(!retry.shouldRetry(400, false, false));
    assert(retry.shouldRetry(500, false, false));
    assert(!retry.shouldRetry(500, true, false));
    assert(!retry.shouldRetry(500, false, true));
    retry.onTxFailed();
    assert(retry.shouldRetry(400, false, false));
    retry.onRetrySent(900);
    assert(retry.attempts == 2 && !retry.retryRequested);
    assert(!retry.shouldRetry(800, false, false));
    retry.onRetrySent(1300);
    assert(retry.attempts == 3);
    assert(!retry.shouldRetry(1500, false, false));
    retry.reset();
    assert(retry.attempts == 0);

    // M3 rejection reason codes for WPA2 handshake diagnostics.
    QCARsn::Profile rsnProfile;
    assert(QCARsn::selectWpa2Personal(rsn, sizeof(rsn), rsnProfile) == QCARsn::Status::Selected);
    QCAWpa2::Handshake errExchange;
    assert(errExchange.begin(crypto, pmk, station, ap, rsnProfile, snonce, m1, sizeof(m1),
                             msg2, sizeof(msg2), msg2Length));
    uint8_t badKeyInfoM3[sizeof(m3)];
    memcpy(badKeyInfoM3, m3, sizeof(m3));
    badKeyInfoM3[6] ^= 0x04;
    assert(!errExchange.finish(crypto, badKeyInfoM3, sizeof(badKeyInfoM3), keys, msg4, sizeof(msg4),
                               msg4Length, &err));
    assert(err == QCAWpa2::FinishError::KeyInfo &&
           strcmp(QCAWpa2::finishErrorCode(err), "ki") == 0);

    uint8_t badMicM3[sizeof(m3)];
    memcpy(badMicM3, m3, sizeof(m3));
    badMicM3[81] ^= 0x01;
    assert(!errExchange.finish(crypto, badMicM3, sizeof(badMicM3), keys, msg4, sizeof(msg4),
                               msg4Length, &err));
    assert(err == QCAWpa2::FinishError::Mic &&
           strcmp(QCAWpa2::finishErrorCode(err), "mic") == 0);

    QCAJoinDiag::PostM3State postM3;
    assert(!postM3.onM4Acked() && !postM3.onPairwiseInstalled() && !postM3.onGroupInstalled());

    // M4 completion before PTK/GTK indications.
    postM3.begin();
    assert(!postM3.onM4Acked());
    assert(!postM3.onGroupInstalled()); // Cannot complete GTK before PTK.
    assert(postM3.onPairwiseInstalled());
    assert(!postM3.onPairwiseInstalled()); // Ignore duplicate Pairwise SEC_IND.
    assert(postM3.onGroupInstalled());
    assert(!postM3.onGroupInstalled()); // Ignore duplicate Group SEC_IND.

    // PTK completes, then M4 completes, then GTK authorizes.
    postM3.begin();
    assert(postM3.onPairwiseInstalled());
    assert(!postM3.onM4Acked());
    assert(!postM3.onM4Acked());
    assert(postM3.onGroupInstalled());

    // PTK and GTK complete before M4 TX completion arrives.
    postM3.begin();
    assert(postM3.onPairwiseInstalled());
    assert(!postM3.onGroupInstalled());
    assert(postM3.onM4Acked());
    postM3.reset();
    assert(!postM3.active && !postM3.onM4Acked());

    assert(QCAJoinDiag::selectTxPowerHalfDbm(0) == 40);
    assert(QCAJoinDiag::selectTxPowerHalfDbm(20) == 40);
    assert(QCAJoinDiag::selectTxPowerHalfDbm(46) == 46);
    assert(QCAJoinDiag::selectTxPowerHalfDbm(63) == 60);
    assert(QCAJoinDiag::encodeChannelRegInfo0(46) == ((46U << 8) | (46U << 16)));
    assert(QCAJoinDiag::encodeChannelRegInfo1(46) == (46U << 8));

    // 802.11n HT + WMM IE parsing, AssocReq building, and peer/VDEV negotiation.
    uint8_t htCapIe[QCAStationManagement::kHtCapElementSize] = {};
    const uint16_t apHtCapInfo = 0x016f; // LDPC | 20/40 | SGI20 | SGI40 | RX_STBC(1)
    assert(QCAStationManagement::buildHtCapabilities(htCapIe, sizeof(htCapIe), apHtCapInfo, 0x1b, 0xff) ==
           QCAStationManagement::kHtCapElementSize);
    uint8_t apIes[128] = {};
    size_t apIeLen = 0;
    memcpy(apIes + apIeLen, htCapIe, sizeof(htCapIe));
    apIeLen += sizeof(htCapIe);
    apIes[apIeLen++] = QCAStationManagement::kHtOpElementId;
    apIes[apIeLen++] = 22;
    apIes[apIeLen++] = 6;    // primary channel 6
    apIes[apIeLen++] = 0x00; // 20 MHz only
    apIeLen += 20;
    const uint8_t wmmParam[26] = {
        221, 24, 0x00, 0x50, 0xf2, 0x02, 0x01, 0x01, 0x80
    };
    memcpy(apIes + apIeLen, wmmParam, sizeof(wmmParam));
    apIeLen += sizeof(wmmParam);

    QCAStationManagement::HtWmmApCaps apCaps = {};
    assert(QCAStationManagement::extractHtWmmCaps(apIes, apIeLen, apCaps));
    assert(apCaps.hasHt && apCaps.hasHtOp && apCaps.hasWmm);
    assert(!apCaps.allow40MHz && apCaps.secChanOffset == 0);
    assert(apCaps.htCapInfo == apHtCapInfo && apCaps.ampduParams == 0x1b && apCaps.mcsRxMask[0] == 0xff);

    const uint32_t cardHtCaps = QCAJoinDiag::kWmiHtCapEnabled | QCAJoinDiag::kWmiHtCapHt20Sgi |
        QCAJoinDiag::kWmiHtCapHt40Sgi | QCAJoinDiag::kWmiHtCapRxLdpc | QCAJoinDiag::kWmiHtCapRxStbcMask;
    const auto vdev20 = QCAJoinDiag::selectVdev2GConfig(
        6, cardHtCaps, apCaps.hasHt, apCaps.allow40MHz, apCaps.secChanOffset);
    assert(vdev20.allowHt && vdev20.chWidth == 20 && vdev20.freq == 2437 && vdev20.center1 == 2437);
    assert(vdev20.phyMode == QCAJoinDiag::kWmiPhyMode11NgHt20);
    assert((vdev20.localHtCapInfo & 0x0002U) == 0 && (vdev20.localHtCapInfo & 0x0021U) == 0x0021U);

    // HT40+ allowed on channel 6, clamped to HT20 on channel 9 (exceeds 1..11).
    const auto vdev40Ok = QCAJoinDiag::selectVdev2GConfig(6, cardHtCaps, true, true, 1);
    assert(vdev40Ok.chWidth == 40 && vdev40Ok.center1 == 2447 &&
           vdev40Ok.phyMode == QCAJoinDiag::kWmiPhyMode11NgHt40 &&
           (vdev40Ok.localHtCapInfo & 0x0042U) == 0x0042U);
    const auto vdev40Clamped = QCAJoinDiag::selectVdev2GConfig(9, cardHtCaps, true, true, 1);
    assert(vdev40Clamped.chWidth == 20 && vdev40Clamped.center1 == 2452 &&
           vdev40Clamped.phyMode == QCAJoinDiag::kWmiPhyMode11NgHt20);

    uint8_t staHtIe[QCAStationManagement::kHtCapElementSize] = {};
    assert(QCAStationManagement::buildHtCapabilities(staHtIe, sizeof(staHtIe), vdev20.localHtCapInfo) ==
           sizeof(staHtIe));
    uint8_t assocReq[256] = {};
    const uint8_t ssid[] = {'T', 'e', 's', 't'};
    const size_t assocReqLen = QCAStationManagement::buildAssociation(
        assocReq, sizeof(assocReq), station, ap, 7, ssid, sizeof(ssid),
        rsn, sizeof(rsn), staHtIe, sizeof(staHtIe), true);
    assert(assocReqLen > 28 + sizeof(rsn) + sizeof(staHtIe) + sizeof(QCAStationManagement::kWmmInfoElement));
    assert(QCAStationManagement::validTrailingElements(assocReq, QCAStationManagement::kHeaderLength + 4, assocReqLen));
    QCAStationManagement::HtWmmApCaps assocReqCaps = {};
    assert(QCAStationManagement::extractHtWmmCaps(
        assocReq + QCAStationManagement::kHeaderLength + 4,
        assocReqLen - (QCAStationManagement::kHeaderLength + 4), assocReqCaps));
    assert(assocReqCaps.hasHt && assocReqCaps.hasWmm && assocReqCaps.mcsRxMask[0] == 0xff);

    const auto peer20 = QCAJoinDiag::negotiatePeerHt(
        cardHtCaps, vdev20.localHtCapInfo, vdev20.allowHt, vdev20.chWidth,
        true, apCaps.hasWmm, apCaps.hasHt, apCaps.htCapInfo, apCaps.ampduParams, apCaps.mcsRxMask[0]);
    assert(peer20.isHt && peer20.isQos && peer20.isSgi && peer20.bwMHz == 20);
    assert(peer20.phyMode == QCAJoinDiag::kWmiPhyMode11NgHt20);
    assert((peer20.peerFlags & (QCAJoinDiag::kWmiPeerAuth | QCAJoinDiag::kWmiPeerQos |
                                 QCAJoinDiag::kWmiPeerNeedPtk4Way | QCAJoinDiag::kWmiPeerHt |
                                 QCAJoinDiag::kWmiPeerLdpc)) ==
           (QCAJoinDiag::kWmiPeerAuth | QCAJoinDiag::kWmiPeerQos |
            QCAJoinDiag::kWmiPeerNeedPtk4Way | QCAJoinDiag::kWmiPeerHt | QCAJoinDiag::kWmiPeerLdpc));
    assert((peer20.rateCaps & (QCAJoinDiag::kWmiRcHtFlag | QCAJoinDiag::kWmiRcSgiFlag)) ==
           (QCAJoinDiag::kWmiRcHtFlag | QCAJoinDiag::kWmiRcSgiFlag));
    assert(peer20.maxMpdu == 65535 && peer20.mpduDensity == 8 && peer20.htRateCount == 8);
    assert(peer20.maxMcs == 7 && peer20.linkRateMbps == 72);

    const auto peerLegacy = QCAJoinDiag::negotiatePeerHt(
        cardHtCaps, vdev20.localHtCapInfo, vdev20.allowHt, vdev20.chWidth,
        true, false, false, 0, 0, 0);
    assert(!peerLegacy.isHt && !peerLegacy.isQos && peerLegacy.phyMode == QCAJoinDiag::kWmiPhyMode11G &&
           peerLegacy.htRateCount == 0 && peerLegacy.linkRateMbps == 54);

    // 5 GHz + 802.11ac VHT channel table, IE parsing, AssocReq building, and negotiation.
    assert(QCAScanChannels::is2GHzChannel(6) && !QCAScanChannels::is5GHzChannel(6));
    assert(QCAScanChannels::is5GHzChannel(48) && !QCAScanChannels::isDfsChannel5G(48));
    assert(QCAScanChannels::is5GHzChannel(52) && QCAScanChannels::isDfsChannel5G(52));
    assert(QCAScanChannels::isValidChannel(165) && !QCAScanChannels::isDfsChannel5G(165));
    assert(QCAScanChannels::channelToFrequency(6) == 2437 &&
           QCAScanChannels::channelToFrequency(48) == 5240 &&
           QCAScanChannels::channelToFrequency(165) == 5825);
    assert(QCAScanChannels::frequencyToChannel(2437) == 6 &&
           QCAScanChannels::frequencyToChannel(5240) == 48 &&
           QCAScanChannels::frequencyToChannel(5825) == 165 &&
           QCAScanChannels::frequencyToChannel(5900) == 0);
    assert(QCAScanChannels::vht80CenterChannel(48) == 42 &&
           QCAScanChannels::vht80CenterChannel(149) == 155 &&
           QCAScanChannels::vht80CenterChannel(165) == 0);

    // 5 GHz AssocReq omits CCK/Tag 50, uses 8 OFDM rates, and encodes VHT Cap IE (191).
    const uint32_t hwVhtCaps = 0x339011b2U; // Matches live QCA9377 service-ready vhtCaps
    const uint32_t localVhtCap = QCAJoinDiag::buildLocalVhtCapInfo(hwVhtCaps, 1U);
    assert(localVhtCap == 0x33800132U);
    assert((localVhtCap & (QCAJoinDiag::kWmiVhtCapChanWidthMask | QCAJoinDiag::kWmiVhtCapSgi160 |
                           QCAJoinDiag::kWmiVhtCapTxStbc | QCAJoinDiag::kWmiVhtCapSuBfer |
                           QCAJoinDiag::kWmiVhtCapSuBfee | QCAJoinDiag::kWmiVhtCapBfeeStsMask |
                           QCAJoinDiag::kWmiVhtCapMuBfer | QCAJoinDiag::kWmiVhtCapMuBfee)) == 0);
    assert((localVhtCap & (QCAJoinDiag::kWmiVhtCapRxLdpc | QCAJoinDiag::kWmiVhtCapSgi80 |
                           0x00000100U)) ==
           (QCAJoinDiag::kWmiVhtCapRxLdpc | QCAJoinDiag::kWmiVhtCapSgi80 | 0x00000100U));

    uint8_t staVhtIe[QCAStationManagement::kVhtCapElementSize] = {};
    assert(QCAStationManagement::buildVhtCapabilities(staVhtIe, sizeof(staVhtIe), localVhtCap, 0xfffeU) ==
           QCAStationManagement::kVhtCapElementSize);
    uint8_t vhtApIes[160] = {};
    size_t vhtApIeLen = 0;
    vhtApIes[vhtApIeLen++] = 1;
    vhtApIes[vhtApIeLen++] = 8;
    memcpy(vhtApIes + vhtApIeLen,
           QCAStationManagement::kSupportedRates + QCAStationManagement::kOfdmRateOffset,
           QCAStationManagement::kOfdmRateCount);
    vhtApIeLen += QCAStationManagement::kOfdmRateCount;
    memcpy(vhtApIes + vhtApIeLen, htCapIe, sizeof(htCapIe));
    vhtApIeLen += sizeof(htCapIe);
    vhtApIes[vhtApIeLen++] = QCAStationManagement::kHtOpElementId;
    vhtApIes[vhtApIeLen++] = 22;
    vhtApIes[vhtApIeLen++] = 48;   // primary ch 48
    vhtApIes[vhtApIeLen++] = 0x07; // secondary below (-1) | 20/40 allowed
    vhtApIeLen += 20;
    uint8_t apVhtCapIe[QCAStationManagement::kVhtCapElementSize] = {};
    const uint32_t apVhtCapInfo = 0x038019b2U; // MaxMPDU 11454 | RXLDPC | SGI80 | TXSTBC | SUBFER | AMPDU exp 7
    assert(QCAStationManagement::buildVhtCapabilities(apVhtCapIe, sizeof(apVhtCapIe), apVhtCapInfo, 0xfffeU) ==
           sizeof(apVhtCapIe));
    memcpy(vhtApIes + vhtApIeLen, apVhtCapIe, sizeof(apVhtCapIe));
    vhtApIeLen += sizeof(apVhtCapIe);
    vhtApIes[vhtApIeLen++] = QCAStationManagement::kVhtOpElementId;
    vhtApIes[vhtApIeLen++] = 5;
    vhtApIes[vhtApIeLen++] = 1;  // 80 MHz
    vhtApIes[vhtApIeLen++] = 42; // CCFS0 = ch 42 (5210 MHz)
    vhtApIes[vhtApIeLen++] = 0;
    vhtApIes[vhtApIeLen++] = 0xff;
    vhtApIes[vhtApIeLen++] = 0xff;
    memcpy(vhtApIes + vhtApIeLen, wmmParam, sizeof(wmmParam));
    vhtApIeLen += sizeof(wmmParam);

    assert(QCARsn::extractBeaconChannel(vhtApIes, vhtApIeLen, 0) == 48);
    assert(QCARsn::extractBeaconChannel(vhtApIes, vhtApIeLen, 48) == 48);

    QCAStationManagement::LegacyRates ofdmRates = {};
    assert(QCAStationManagement::selectLegacyRates(vhtApIes, vhtApIeLen, ofdmRates, true));
    assert(ofdmRates.count == 8);
    for (size_t i = 0; i < ofdmRates.count; ++i) assert((ofdmRates.rates[i] & 0x80U) == 0);

    QCAStationManagement::HtWmmApCaps vhtApCaps = {};
    assert(QCAStationManagement::extractHtWmmCaps(vhtApIes, vhtApIeLen, vhtApCaps));
    assert(vhtApCaps.hasHt && vhtApCaps.hasHtOp && vhtApCaps.hasVht && vhtApCaps.hasVhtOp && vhtApCaps.hasWmm);
    assert(vhtApCaps.allow40MHz && vhtApCaps.secChanOffset == -1);
    assert(vhtApCaps.vhtOpWidth == 1 && vhtApCaps.vhtCenterSeg0 == 42 && vhtApCaps.vhtRxMcsMap == 0xfffeU);

    const auto vdev5g80 = QCAJoinDiag::selectVdevChannelConfig(
        48, cardHtCaps, vhtApCaps.hasHt, vhtApCaps.allow40MHz, vhtApCaps.secChanOffset,
        hwVhtCaps, 0xfffeU, vhtApCaps.hasVht, vhtApCaps.vhtOpWidth, vhtApCaps.vhtCenterSeg0, 1U);
    assert(vdev5g80.fiveGHz && vdev5g80.allowHt && vdev5g80.allowVht);
    assert(vdev5g80.freq == 5240 && vdev5g80.center1 == 5210 && vdev5g80.chWidth == 80);
    assert(vdev5g80.phyMode == QCAJoinDiag::kWmiPhyMode11AcVht80);
    assert((vdev5g80.localHtCapInfo & 0x1000U) == 0); // DSSS_CCK40 cleared on 5 GHz
    assert(vdev5g80.localVhtMcsMap == 0xfffeU);

    uint8_t assoc5g[256] = {};
    const size_t assoc5gLen = QCAStationManagement::buildAssociation(
        assoc5g, sizeof(assoc5g), station, ap, 9, ssid, sizeof(ssid),
        rsn, sizeof(rsn), staHtIe, sizeof(staHtIe), true, true, staVhtIe, sizeof(staVhtIe));
    assert(assoc5gLen > 0 && QCAStationManagement::read16(assoc5g + QCAStationManagement::kHeaderLength) == 0x0011U);
    assert(QCAStationManagement::validTrailingElements(assoc5g, QCAStationManagement::kHeaderLength + 4, assoc5gLen));
    bool sawTag1 = false, sawTag50 = false, sawTag191 = false;
    for (size_t off = QCAStationManagement::kHeaderLength + 4; off < assoc5gLen; off += 2 + assoc5g[off + 1]) {
        if (assoc5g[off] == 1) { sawTag1 = true; assert(assoc5g[off + 1] == 8); }
        if (assoc5g[off] == 50) sawTag50 = true;
        if (assoc5g[off] == QCAStationManagement::kVhtCapElementId) sawTag191 = true;
    }
    assert(sawTag1 && !sawTag50 && sawTag191);

    const auto peerVht80 = QCAJoinDiag::negotiatePeerConfig(
        vdev5g80, cardHtCaps, true, vhtApCaps.hasWmm, vhtApCaps.hasHt,
        vhtApCaps.htCapInfo, vhtApCaps.ampduParams, vhtApCaps.mcsRxMask[0],
        vhtApCaps.hasVht, vhtApCaps.vhtCapInfo, vhtApCaps.vhtRxMcsMap, vhtApCaps.vhtTxMcsMap);
    assert(peerVht80.isHt && peerVht80.isVht && peerVht80.isQos && peerVht80.isSgi);
    assert(peerVht80.bwMHz == 80 && peerVht80.maxMcs == 9 && peerVht80.linkRateMbps == 433);
    assert(peerVht80.phyMode == QCAJoinDiag::kWmiPhyMode11AcVht80);
    assert((peerVht80.peerFlags & (QCAJoinDiag::kWmiPeerHt | QCAJoinDiag::kWmiPeer40Mhz |
                                   QCAJoinDiag::kWmiPeerVht | QCAJoinDiag::kWmiPeer80Mhz |
                                   QCAJoinDiag::kWmiPeerStbc | QCAJoinDiag::kWmiPeerLdpc)) ==
           (QCAJoinDiag::kWmiPeerHt | QCAJoinDiag::kWmiPeer40Mhz |
            QCAJoinDiag::kWmiPeerVht | QCAJoinDiag::kWmiPeer80Mhz |
            QCAJoinDiag::kWmiPeerStbc | QCAJoinDiag::kWmiPeerLdpc));
    assert(peerVht80.vhtRxMcsMap == 0xfffeU && peerVht80.vhtTxMcsMap == 0xfffeU);

    // 5 GHz VHT40, 20 MHz ch 165 clamp, HT40 fallback (no VHT), and 11a legacy fallback.
    const auto vdev5g40 = QCAJoinDiag::selectVdevChannelConfig(
        48, cardHtCaps, true, true, -1, hwVhtCaps, 0xfffeU, true, 0, 0, 1U);
    assert(vdev5g40.chWidth == 40 && vdev5g40.center1 == 5230 &&
           vdev5g40.phyMode == QCAJoinDiag::kWmiPhyMode11AcVht40);
    const auto peerVht40 = QCAJoinDiag::negotiatePeerConfig(
        vdev5g40, cardHtCaps, true, true, true, apHtCapInfo, 0x1b, 0xff,
        true, apVhtCapInfo, 0xfffeU, 0xfffeU);
    assert(peerVht40.isVht && peerVht40.bwMHz == 40 && peerVht40.maxMcs == 9 && peerVht40.linkRateMbps == 200);
    assert((peerVht40.peerFlags & QCAJoinDiag::kWmiPeer80Mhz) == 0);

    const auto vdev5g165 = QCAJoinDiag::selectVdevChannelConfig(
        165, cardHtCaps, true, true, 1, hwVhtCaps, 0xfffeU, true, 1, 155, 1U);
    assert(vdev5g165.chWidth == 20 && vdev5g165.center1 == 5825 &&
           vdev5g165.phyMode == QCAJoinDiag::kWmiPhyMode11AcVht20);
    const auto peerVht20 = QCAJoinDiag::negotiatePeerConfig(
        vdev5g165, cardHtCaps, true, true, true, apHtCapInfo, 0x1b, 0xff,
        true, apVhtCapInfo, 0xfffeU, 0xfffeU);
    assert(peerVht20.isVht && peerVht20.bwMHz == 20 && peerVht20.maxMcs == 8 && peerVht20.linkRateMbps == 87);

    const auto vdev5gHt40 = QCAJoinDiag::selectVdevChannelConfig(48, cardHtCaps, true, true, -1);
    assert(!vdev5gHt40.allowVht && vdev5gHt40.chWidth == 40 && vdev5gHt40.center1 == 5230 &&
           vdev5gHt40.phyMode == QCAJoinDiag::kWmiPhyMode11NaHt40);
    const auto peer5gHt40 = QCAJoinDiag::negotiatePeerConfig(
        vdev5gHt40, cardHtCaps, true, true, true, apHtCapInfo, 0x1b, 0xff);
    assert(!peer5gHt40.isVht && peer5gHt40.isHt && peer5gHt40.bwMHz == 40 &&
           peer5gHt40.linkRateMbps == 150 && peer5gHt40.phyMode == QCAJoinDiag::kWmiPhyMode11NaHt40);

    const auto peer5g11a = QCAJoinDiag::negotiatePeerConfig(
        vdev5g165, cardHtCaps, true, false, false, 0, 0, 0);
    assert(!peer5g11a.isHt && !peer5g11a.isVht && peer5g11a.phyMode == QCAJoinDiag::kWmiPhyMode11A &&
           peer5g11a.linkRateMbps == 54);

    std::puts("Independent WPA2 CCMP/TKIP-group M2/M3/M4, GTK rekey, IE channel, 2G/5G HT/VHT, and diag tests passed");
}
