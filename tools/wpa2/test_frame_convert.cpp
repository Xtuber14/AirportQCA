#include <cassert>
#include <cstdio>
#include <cstring>
#include <vector>
#include "QCAFrameConvert.hpp"
#include "QCAEapolM1.hpp"

int main()
{
    const uint8_t da[6] = {0x00, 0x11, 0x22, 0x33, 0x44, 0x55};
    const uint8_t sa[6] = {0xaa, 0xbb, 0xcc, 0xdd, 0xee, 0xff};
    const uint8_t bssid[6] = {0x12, 0x34, 0x56, 0x78, 0x9a, 0xbc};

    // 1. NativeWifi 3-addr QoS + 2B align pad + 8B stripped-IV absence, ARP payload.
    std::vector<uint8_t> qosPadded(28 + 8 + 28, 0);
    qosPadded[0] = 0x88; // QoS Data
    qosPadded[1] = 0x42; // FromDS + Protected (decrypted by HW)
    memcpy(qosPadded.data() + 4, da, 6);
    memcpy(qosPadded.data() + 10, bssid, 6);
    memcpy(qosPadded.data() + 16, sa, 6);
    const uint8_t arpSnap[] = {0xaa, 0xaa, 0x03, 0x00, 0x00, 0x00, 0x08, 0x06};
    memcpy(qosPadded.data() + 28, arpSnap, sizeof(arpSnap));
    qosPadded[36] = 0xca;
    qosPadded[63] = 0xfe;

    std::vector<std::vector<uint8_t>> emitted;
    assert(QCAFrameConvert::extractEthernetFrames(
        qosPadded.data(), qosPadded.size(), QCAHTTRx::Decap::NativeWifi, bssid,
        [&](const uint8_t *eth, size_t len) {
            emitted.emplace_back(eth, eth + len);
        }));
    assert(emitted.size() == 1 && emitted[0].size() == 14 + 28);
    assert(memcmp(emitted[0].data(), da, 6) == 0);
    assert(memcmp(emitted[0].data() + 6, sa, 6) == 0);
    assert(emitted[0][12] == 0x08 && emitted[0][13] == 0x06);
    assert(emitted[0][14] == 0xca && emitted[0].back() == 0xfe);

    // 2. Null Data frame must produce zero Ethernet frames.
    std::vector<uint8_t> nullData(24, 0);
    nullData[0] = 0x48;
    nullData[1] = 0x02;
    emitted.clear();
    assert(!QCAFrameConvert::extractEthernetFrames(
        nullData.data(), nullData.size(), QCAHTTRx::Decap::NativeWifi, bssid,
        [&](const uint8_t *eth, size_t len) {
            emitted.emplace_back(eth, eth + len);
        }));
    assert(emitted.empty());

    // 3. Protected A-MSDU with two IPv4 subframes (padded first subframe).
    std::vector<uint8_t> amsdu(28, 0);
    amsdu[0] = 0x88;
    amsdu[1] = 0x42;
    memcpy(amsdu.data() + 4, da, 6);
    memcpy(amsdu.data() + 10, bssid, 6);
    memcpy(amsdu.data() + 16, sa, 6);
    amsdu[24] = 0x80; // A-MSDU bit
    auto pushSub = [&](uint8_t tag, size_t bodyLen, bool padTo4) {
        const size_t msduLen = 8 + bodyLen;
        std::vector<uint8_t> sub(14 + msduLen, 0);
        memcpy(sub.data(), da, 6);
        memcpy(sub.data() + 6, sa, 6);
        sub[12] = static_cast<uint8_t>(msduLen >> 8);
        sub[13] = static_cast<uint8_t>(msduLen);
        const uint8_t ipSnap[] = {0xaa, 0xaa, 0x03, 0, 0, 0, 0x08, 0x00};
        memcpy(sub.data() + 14, ipSnap, 8);
        sub[22] = tag;
        if (padTo4) while (sub.size() % 4) sub.push_back(0);
        amsdu.insert(amsdu.end(), sub.begin(), sub.end());
    };
    pushSub(0x45, 5, true);
    pushSub(0x60, 4, false);
    emitted.clear();
    assert(QCAFrameConvert::extractEthernetFrames(
        amsdu.data(), amsdu.size(), QCAHTTRx::Decap::NativeWifi, bssid,
        [&](const uint8_t *eth, size_t len) {
            emitted.emplace_back(eth, eth + len);
        }));
    assert(emitted.size() == 2);
    assert(emitted[0].size() == 19 && emitted[0][14] == 0x45);
    assert(emitted[1].size() == 18 && emitted[1][14] == 0x60);

    // 4. QCAHTTRx::inOrderPayload accepts hardware-decrypted protected frames without error bits.
    uint8_t ind[8 + 8] = {QCAHTTRx::kInOrderAddressIndication, 0, 5, 0, 1, 0, 1, 0};
    ind[8 + 4] = static_cast<uint8_t>(qosPadded.size());
    std::vector<uint8_t> dmaBuf(QCAHTTRx::kBufferSize, 0);
    dmaBuf[QCAHTTRx::kAttentionOffset + 3] = 0x80; // MSDU_DONE
    dmaBuf[12] = 0x00;
    dmaBuf[13] = 0x20; // kProtectedMpdu (1 << 13)
    dmaBuf[32 + 1] = static_cast<uint8_t>(QCAHTTRx::Decap::NativeWifi); // decap format << 8
    dmaBuf[56 + 1] = 0xc0; // first & last MSDU (bits 14..15)
    QCAHTTRx::Payload payload = {};
    assert(QCAHTTRx::inOrderPayload(ind, ind + 8, dmaBuf.data(), payload));
    assert(payload.encrypted && payload.format == QCAHTTRx::Decap::NativeWifi &&
           payload.length == qosPadded.size() && payload.peer == 5 && payload.vdev == 1);
    dmaBuf[QCAHTTRx::kAttentionOffset + 3] |= 0x20; // DECRYPT_ERR (bit 29)
    assert(!QCAHTTRx::inOrderPayload(ind, ind + 8, dmaBuf.data(), payload));

    // 5. Multi-buffer A-MSDU chain descriptors (first=1/last=0, first=0/last=1) and DropReasons.
    dmaBuf[QCAHTTRx::kAttentionOffset + 3] = 0x80; // clear error bit
    QCAHTTRx::DropReason reason = QCAHTTRx::DropReason::None;
    uint32_t badWord = 0;

    // first_msdu=1, last_msdu=0 rejected for single-MSDU API, accepted when allowAmsdu=true.
    dmaBuf[56 + 1] = 0x40; // bit 14 only
    assert(!QCAHTTRx::inOrderPayload(ind, ind + 8, dmaBuf.data(), payload));
    assert(QCAHTTRx::inspectInOrderMsdu(ind, ind + 8, dmaBuf.data(), payload, false, reason, badWord) == false &&
           reason == QCAHTTRx::DropReason::Continuation);
    assert(QCAHTTRx::inspectInOrderMsdu(ind, ind + 8, dmaBuf.data(), payload, true, reason, badWord) &&
           payload.isFirstMsdu && !payload.isLastMsdu && payload.encrypted);

    // first_msdu=0, last_msdu=1 accepted with Dot3Snap (3) format too.
    dmaBuf[56 + 1] = 0x80; // bit 15 only
    dmaBuf[32 + 1] = static_cast<uint8_t>(QCAHTTRx::Decap::Dot3Snap);
    assert(QCAHTTRx::inspectInOrderMsdu(ind, ind + 8, dmaBuf.data(), payload, true, reason, badWord) &&
           !payload.isFirstMsdu && payload.isLastMsdu && payload.format == QCAHTTRx::Decap::Dot3Snap);

    // Headerless 802.3 SNAP A-MSDU continuation subframe decoded even when marked NativeWifi.
    std::vector<uint8_t> subEth(14 + 8 + 12, 0);
    memcpy(subEth.data(), da, 6);
    memcpy(subEth.data() + 6, sa, 6);
    subEth[12] = 0x00;
    subEth[13] = 20;
    const uint8_t ipSnapSub[] = {0xaa, 0xaa, 0x03, 0, 0, 0, 0x08, 0x00};
    memcpy(subEth.data() + 14, ipSnapSub, 8);
    subEth[22] = 0x45;
    subEth[33] = 0x99;
    emitted.clear();
    assert(!QCAFrameConvert::extractEthernetFrames(
        subEth.data(), subEth.size(), QCAHTTRx::Decap::NativeWifi, bssid,
        [&](const uint8_t *eth, size_t len) { emitted.emplace_back(eth, eth + len); }, false));
    assert(QCAFrameConvert::extractEthernetFrames(
        subEth.data(), subEth.size(), QCAHTTRx::Decap::NativeWifi, bssid,
        [&](const uint8_t *eth, size_t len) { emitted.emplace_back(eth, eth + len); }, true));
    assert(emitted.size() == 1 && emitted[0].size() == 14 + 12 &&
           emitted[0][12] == 0x08 && emitted[0][13] == 0x00 &&
           emitted[0][14] == 0x45 && emitted[0].back() == 0x99);

    std::puts("HTT RX protected-frame acceptance, multi-buffer A-MSDU, and NativeWifi/Ethernet conversion tests passed");
}
