// The firmware channel table for the restricted scan profiles.
#ifndef QCA_SCAN_CHANNELS_HPP
#define QCA_SCAN_CHANNELS_HPP

#include <stdint.h>

namespace QCAScanChannels {
constexpr uint8_t kTestChannels[] = {
    1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11,
    36, 40, 44, 48, 52, 56, 60, 64,
    100, 104, 108, 112, 116, 120, 124, 128, 132, 136, 140, 144,
    149, 153, 157, 161, 165
};

#if QCA_PASSIVE_SCAN_TEST || QCA_ACTIVE_SCAN_TEST
static constexpr auto &kAdvertisedChannels = kTestChannels;
#else
constexpr uint8_t kAdvertisedChannels[] = {
    1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11,
    36, 40, 44, 48, 52, 56, 60, 64,
    100, 104, 108, 112, 116, 120, 124, 128, 132, 136, 140, 144,
    149, 153, 157, 161, 165
};
#endif

inline constexpr bool is2GHzChannel(uint32_t channel)
{
    return channel >= 1 && channel <= 11;
}

inline constexpr bool is5GHzChannel(uint32_t channel)
{
    return (channel >= 36 && channel <= 64 && ((channel - 36) % 4 == 0)) ||
           (channel >= 100 && channel <= 144 && ((channel - 100) % 4 == 0)) ||
           (channel >= 149 && channel <= 165 && ((channel - 149) % 4 == 0));
}

inline constexpr bool isDfsChannel5G(uint32_t channel)
{
    return is5GHzChannel(channel) && channel >= 52 && channel <= 144;
}

inline constexpr bool isValidChannel(uint32_t channel)
{
    return is2GHzChannel(channel) || is5GHzChannel(channel);
}

inline constexpr uint8_t vht80CenterChannel(uint32_t channel)
{
    return (channel >= 36 && channel <= 48) ? 42 :
           (channel >= 52 && channel <= 64) ? 58 :
           (channel >= 100 && channel <= 112) ? 106 :
           (channel >= 116 && channel <= 128) ? 122 :
           (channel >= 132 && channel <= 144) ? 138 :
           (channel >= 149 && channel <= 161) ? 155 : 0;
}

inline constexpr uint32_t channelToFrequency(uint32_t channel)
{
    return (channel >= 1 && channel <= 13)
               ? (2407U + channel * 5U)
               : ((channel == 14)
                      ? 2484U
                      : (is5GHzChannel(channel) ? (5000U + channel * 5U) : 0U));
}

inline constexpr uint8_t frequencyToChannel(uint32_t mhz)
{
    return (mhz >= 2412U && mhz <= 2462U && ((mhz - 2407U) % 5U == 0))
               ? static_cast<uint8_t>((mhz - 2407U) / 5U)
               : ((mhz >= 5180U && mhz <= 5825U && ((mhz - 5000U) % 5U == 0) &&
                   is5GHzChannel((mhz - 5000U) / 5U))
                      ? static_cast<uint8_t>((mhz - 5000U) / 5U)
                      : 0);
}

inline constexpr bool includes(const uint8_t *requested, uint8_t channel)
{
    return !requested || (requested[channel / 8] & (1U << (channel % 8))) != 0;
}
}

#endif
