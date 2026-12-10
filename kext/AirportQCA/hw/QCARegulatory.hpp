/*
 * Copyright (c) 2008-2009 Atheros Communications Inc.
 *
 * Permission to use, copy, modify, and/or distribute this software for any
 * purpose with or without fee is hereby granted, provided that the above
 * copyright notice and this permission notice appear in all copies.
 *
 * THE SOFTWARE IS PROVIDED "AS IS" AND THE AUTHOR DISCLAIMS ALL WARRANTIES
 * WITH REGARD TO THIS SOFTWARE INCLUDING ALL IMPLIED WARRANTIES OF
 * MERCHANTABILITY AND FITNESS. IN NO EVENT SHALL THE AUTHOR BE LIABLE FOR
 * ANY SPECIAL, DIRECT, INDIRECT, OR CONSEQUENTIAL DAMAGES OR ANY DAMAGES
 * WHATSOEVER RESULTING FROM LOSS OF USE, DATA OR PROFITS, WHETHER IN AN
 * ACTION OF CONTRACT, NEGLIGENCE OR OTHER TORTIOUS ACTION, ARISING OUT OF
 * OR IN CONNECTION WITH THE USE OR PERFORMANCE OF THIS SOFTWARE.
 */

#ifndef QCA_REGULATORY_HPP
#define QCA_REGULATORY_HPP

#include <stdint.h>

namespace QCARegulatory {

// Board regulatory and CTL mappings from Linux drivers/net/wireless/ath/regd_common.h.
struct Domain {
    uint16_t code;
    uint8_t ctl2GHz;
    uint8_t ctl5GHz;
};

constexpr Domain kDomains[] = {
    {0x03, 0x30, 0xff}, // NULL1_WORLD
    {0x07, 0x30, 0xff}, // NULL1_ETSIB
    {0x08, 0x30, 0xff}, // NULL1_ETSIC
    {0x10, 0x10, 0x10}, // FCC1_FCCA
    {0x11, 0x30, 0x10}, // FCC1_WORLD
    {0x12, 0x10, 0x10}, // FCC4_FCCA
    {0x13, 0x10, 0x10}, // FCC5_FCCA
    {0x14, 0x10, 0x10}, // FCC6_FCCA
    {0x20, 0x10, 0x10}, // FCC2_FCCA
    {0x21, 0x30, 0x10}, // FCC2_WORLD
    {0x22, 0x30, 0x10}, // FCC2_ETSIC
    {0x23, 0x30, 0x10}, // FCC6_WORLD
    {0x30, 0x30, 0x30}, // ETSI4_WORLD
    {0x31, 0x30, 0x30}, // FRANCE_RES
    {0x32, 0x30, 0x30}, // ETSI3_ETSIA
    {0x34, 0x30, 0x30}, // ETSI6_WORLD
    {0x35, 0x30, 0x30}, // ETSI2_WORLD
    {0x36, 0x30, 0x30}, // ETSI3_WORLD
    {0x37, 0x30, 0x30}, // ETSI1_WORLD
    {0x39, 0x30, 0x30}, // ETSI5_WORLD
    {0x3a, 0x10, 0x10}, // FCC3_FCCA
    {0x3b, 0x30, 0x10}, // FCC3_WORLD
    {0x3d, 0x30, 0x30}, // ETSI8_WORLD
    {0x3e, 0x30, 0x30}, // ETSI9_WORLD
    {0x3f, 0x30, 0x10}, // FCC3_ETSIC
    {0x40, 0x40, 0x40}, // MKK1_MKKA
    {0x41, 0x40, 0x40}, // MKK1_MKKB
    {0x42, 0x30, 0x10}, // APL4_WORLD
    {0x43, 0x40, 0x40}, // MKK2_MKKA
    {0x45, 0x30, 0x10}, // APL2_WORLD
    {0x47, 0x30, 0x10}, // APL3_WORLD
    {0x48, 0x10, 0x40}, // MKK1_FCCA
    {0x49, 0xff, 0x10}, // APL2_APLD
    {0x4a, 0x40, 0x40}, // MKK1_MKKA1
    {0x4b, 0x40, 0x40}, // MKK1_MKKA2
    {0x4c, 0x40, 0x40}, // MKK1_MKKC
    {0x4d, 0x10, 0x10}, // APL2_FCCA
    {0x50, 0x10, 0x10}, // APL3_FCCA
    {0x52, 0x30, 0x10}, // APL1_WORLD
    {0x55, 0x30, 0x10}, // APL1_ETSIC
    {0x56, 0x30, 0x10}, // APL2_ETSIC
    {0x58, 0x30, 0x10}, // APL5_WORLD
    {0x5a, 0x30, 0x30}, // APL13_WORLD
    {0x5b, 0x30, 0x30}, // APL6_WORLD
    {0x5c, 0x10, 0x10}, // APL7_FCCA
    {0x5d, 0x30, 0x30}, // APL8_WORLD
    {0x5e, 0x30, 0x30}, // APL9_WORLD
    {0x5f, 0x30, 0x30}, // APL10_WORLD
    {0x60, 0xff, 0xff}, // WOR0_WORLD
    {0x61, 0xff, 0xff}, // WOR1_WORLD
    {0x62, 0xff, 0xff}, // WOR2_WORLD
    {0x63, 0xff, 0xff}, // WOR3_WORLD
    {0x64, 0xff, 0xff}, // WOR4_WORLD
    {0x65, 0xff, 0xff}, // WOR5_ETSIC
    {0x66, 0xff, 0xff}, // WOR01_WORLD
    {0x67, 0xff, 0xff}, // WOR02_WORLD
    {0x68, 0xff, 0xff}, // EU1_WORLD
    {0x69, 0xff, 0xff}, // WOR9_WORLD
    {0x6a, 0xff, 0xff}, // WORA_WORLD
    {0x6b, 0xff, 0xff}, // WORB_WORLD
    {0x6c, 0xff, 0xff}, // WORC_WORLD
    {0x80, 0x40, 0x40}, // MKK3_MKKB
    {0x81, 0x40, 0x40}, // MKK3_MKKA2
    {0x82, 0x40, 0x40}, // MKK3_MKKC
    {0x83, 0x40, 0x40}, // MKK4_MKKB
    {0x84, 0x40, 0x40}, // MKK4_MKKA2
    {0x85, 0x40, 0x40}, // MKK4_MKKC
    {0x86, 0x40, 0x40}, // MKK5_MKKB
    {0x87, 0x40, 0x40}, // MKK5_MKKA2
    {0x88, 0x40, 0x40}, // MKK5_MKKC
    {0x89, 0x40, 0x40}, // MKK6_MKKB
    {0x8a, 0x40, 0x40}, // MKK6_MKKA2
    {0x8b, 0x40, 0x40}, // MKK6_MKKC
    {0x8c, 0x40, 0x40}, // MKK7_MKKB
    {0x8d, 0x40, 0x40}, // MKK7_MKKA2
    {0x8e, 0x40, 0x40}, // MKK7_MKKC
    {0x8f, 0x40, 0x40}, // MKK8_MKKB
    {0x90, 0x40, 0x40}, // MKK8_MKKA2
    {0x91, 0x40, 0x40}, // MKK8_MKKC
    {0x92, 0x40, 0x40}, // MKK14_MKKA1
    {0x93, 0x40, 0x40}, // MKK15_MKKA1
    {0xd0, 0x10, 0x40}, // MKK10_FCCA
    {0xd1, 0x40, 0x40}, // MKK10_MKKA1
    {0xd2, 0x40, 0x40}, // MKK10_MKKC
    {0xd3, 0x40, 0x40}, // MKK10_MKKA2
    {0xd4, 0x40, 0x40}, // MKK11_MKKA
    {0xd5, 0x10, 0x40}, // MKK11_FCCA
    {0xd6, 0x40, 0x40}, // MKK11_MKKA1
    {0xd7, 0x40, 0x40}, // MKK11_MKKC
    {0xd8, 0x40, 0x40}, // MKK11_MKKA2
    {0xd9, 0x40, 0x40}, // MKK12_MKKA
    {0xda, 0x10, 0x40}, // MKK12_FCCA
    {0xdb, 0x40, 0x40}, // MKK12_MKKA1
    {0xdc, 0x40, 0x40}, // MKK12_MKKC
    {0xdd, 0x40, 0x40}, // MKK12_MKKA2
    {0xde, 0x40, 0x40}, // MKK13_MKKB
    {0xf0, 0x40, 0x40}, // MKK3_MKKA
    {0xf1, 0x40, 0x40}, // MKK3_MKKA1
    {0xf2, 0x10, 0x40}, // MKK3_FCCA
    {0xf3, 0x40, 0x40}, // MKK4_MKKA
    {0xf4, 0x40, 0x40}, // MKK4_MKKA1
    {0xf5, 0x10, 0x40}, // MKK4_FCCA
    {0xf6, 0x40, 0x40}, // MKK9_MKKA
    {0xf7, 0x40, 0x40}, // MKK10_MKKA
    {0xf8, 0x40, 0x40}, // MKK6_MKKA1
    {0xf9, 0x10, 0x40}, // MKK6_FCCA
    {0xfa, 0x40, 0x40}, // MKK7_MKKA1
    {0xfb, 0x10, 0x40}, // MKK7_FCCA
    {0xfc, 0x10, 0x40}, // MKK9_FCCA
    {0xfd, 0x40, 0x40}, // MKK9_MKKA1
    {0xfe, 0x40, 0x40}, // MKK9_MKKC
    {0xff, 0x40, 0x40}, // MKK9_MKKA2
};

struct CountryDomain {
    uint16_t country;
    uint16_t domain;
};

constexpr CountryDomain kCountries[] = {
    {8, 0x37}, // AL
    {12, 0x5a}, // DZ
    {31, 0x30}, // AZ
    {32, 0x3b}, // AR
    {36, 0x3b}, // AU
    {40, 0x37}, // AT
    {44, 0x3b}, // BS
    {48, 0x5b}, // BH
    {50, 0x52}, // BD
    {51, 0x30}, // AM
    {52, 0x21}, // BB
    {56, 0x37}, // BE
    {60, 0x3a}, // BM
    {68, 0x55}, // BO
    {70, 0x37}, // BA
    {76, 0x3b}, // BR
    {84, 0x55}, // BZ
    {96, 0x5b}, // BN
    {100, 0x37}, // BG
    {112, 0x37}, // BY
    {116, 0x37}, // KH
    {124, 0x3a}, // CA
    {144, 0x3b}, // LK
    {152, 0x5b}, // CL
    {156, 0x52}, // CN
    {158, 0x50}, // TW
    {170, 0x3b}, // CO
    {188, 0x11}, // CR
    {191, 0x37}, // HR
    {196, 0x37}, // CY
    {203, 0x37}, // CZ
    {208, 0x37}, // DK
    {214, 0x10}, // DO
    {218, 0x11}, // EC
    {222, 0x11}, // SV
    {233, 0x37}, // EE
    {246, 0x37}, // FI
    {250, 0x37}, // FR
    {268, 0x30}, // GE
    {276, 0x37}, // DE
    {300, 0x37}, // GR
    {304, 0x37}, // GL
    {308, 0x3a}, // GD
    {316, 0x10}, // GU
    {320, 0x10}, // GT
    {332, 0x37}, // HT
    {340, 0x3b}, // HN
    {344, 0x3b}, // HK
    {348, 0x37}, // HU
    {352, 0x37}, // IS
    {356, 0x5b}, // IN
    {360, 0x03}, // ID
    {364, 0x52}, // IR
    {372, 0x37}, // IE
    {376, 0x36}, // IL
    {380, 0x37}, // IT
    {388, 0x3b}, // JM
    {392, 0x40}, // JP
    {393, 0x41}, // JP
    {394, 0x48}, // JP
    {395, 0x43}, // JP
    {396, 0x4a}, // JP
    {397, 0x4b}, // JP
    {398, 0x03}, // KZ
    {400, 0x35}, // JO
    {404, 0x52}, // KE
    {408, 0x5e}, // KP
    {410, 0x5e}, // KR
    {411, 0x45}, // K2
    {412, 0x5e}, // K3
    {413, 0x5f}, // K4
    {414, 0x36}, // KW
    {422, 0x03}, // LB
    {428, 0x37}, // LV
    {438, 0x37}, // LI
    {440, 0x37}, // LT
    {442, 0x37}, // LU
    {446, 0x21}, // MO
    {458, 0x11}, // MY
    {470, 0x37}, // MT
    {480, 0x37}, // MU
    {484, 0x10}, // MX
    {492, 0x30}, // MC
    {499, 0x37}, // ME
    {504, 0x42}, // MA
    {512, 0x3b}, // OM
    {524, 0x52}, // NP
    {528, 0x37}, // NL
    {530, 0x37}, // AN
    {533, 0x37}, // AW
    {554, 0x3f}, // NZ
    {558, 0x3a}, // NI
    {578, 0x37}, // NO
    {586, 0x03}, // PK
    {591, 0x10}, // PA
    {598, 0x11}, // PG
    {600, 0x3b}, // PY
    {604, 0x3b}, // PE
    {608, 0x3b}, // PH
    {616, 0x37}, // PL
    {620, 0x37}, // PT
    {630, 0x10}, // PR
    {634, 0x52}, // QA
    {642, 0x37}, // RO
    {643, 0x3d}, // RU
    {682, 0x03}, // SA
    {688, 0x37}, // RS
    {702, 0x3b}, // SG
    {703, 0x37}, // SK
    {704, 0x03}, // VN
    {705, 0x37}, // SI
    {710, 0x3b}, // ZA
    {716, 0x37}, // ZW
    {724, 0x37}, // ES
    {752, 0x37}, // SE
    {756, 0x37}, // CH
    {760, 0x03}, // SY
    {764, 0x3b}, // TH
    {780, 0x3b}, // TT
    {784, 0x03}, // AE
    {788, 0x36}, // TN
    {792, 0x36}, // TR
    {800, 0x3b}, // UG
    {804, 0x3e}, // UA
    {807, 0x37}, // MK
    {818, 0x36}, // EG
    {826, 0x37}, // GB
    {834, 0x52}, // TZ
    {840, 0x3a}, // US
    {841, 0x3a}, // US
    {842, 0x12}, // PS
    {843, 0x3a}, // US
    {858, 0x3b}, // UY
    {860, 0x3a}, // UZ
    {862, 0x56}, // VE
    {887, 0x03}, // YE
    {891, 0x37}, // CS
    {4006, 0x4c}, // JP
    {4007, 0x80}, // JP
    {4008, 0x81}, // JP
    {4009, 0x82}, // JP
    {4010, 0x83}, // JP
    {4011, 0x84}, // JP
    {4012, 0x85}, // JP
    {4013, 0x86}, // JP
    {4014, 0x87}, // JP
    {4015, 0x88}, // JP
    {4016, 0x89}, // JP
    {4017, 0x8a}, // JP
    {4018, 0x8b}, // JP
    {4019, 0x8c}, // JP
    {4020, 0x8d}, // JP
    {4021, 0x8e}, // JP
    {4022, 0x8f}, // JP
    {4023, 0x90}, // JP
    {4024, 0x91}, // JP
    {4025, 0xf0}, // JP
    {4026, 0xf1}, // JP
    {4027, 0xf2}, // JP
    {4028, 0xf4}, // JP
    {4029, 0xf5}, // JP
    {4030, 0xf8}, // JP
    {4031, 0xf9}, // JP
    {4032, 0xfa}, // JP
    {4033, 0xfb}, // JP
    {4034, 0xf6}, // JP
    {4035, 0xf7}, // JP
    {4036, 0xf3}, // JP
    {4037, 0xfc}, // JP
    {4038, 0xfd}, // JP
    {4039, 0xfe}, // JP
    {4040, 0xff}, // JP
    {4041, 0xd0}, // JP
    {4042, 0xd1}, // JP
    {4043, 0xd2}, // JP
    {4044, 0xd3}, // JP
    {4045, 0xd4}, // JP
    {4046, 0xd5}, // JP
    {4047, 0xd6}, // JP
    {4048, 0xd7}, // JP
    {4049, 0xd8}, // JP
    {4050, 0xd9}, // JP
    {4051, 0xda}, // JP
    {4052, 0xdb}, // JP
    {4053, 0xdc}, // JP
    {4054, 0xdd}, // JP
    {4057, 0xde}, // JP
    {4058, 0x92}, // JP
    {4059, 0x93}, // JP
    {5000, 0x23}, // AU
    {5001, 0x14}, // CA
    {5002, 0x30}, // BL
};

inline bool resolve(uint32_t eepromCode, Domain &result)
{
    constexpr uint16_t countryFlag = 0x8000;
    constexpr uint16_t roamingFlag = 0x4000;
    if (eepromCode > UINT16_MAX) return false;

    uint16_t code = static_cast<uint16_t>(eepromCode) & ~roamingFlag;
    if (code & countryFlag) {
        const uint16_t country = code & ~countryFlag;
        code = 0;
        for (const auto &entry : kCountries) {
            if (entry.country != country) continue;
            code = entry.domain;
            break;
        }
    }
    for (const auto &entry : kDomains) {
        if (entry.code != code) continue;
        result = entry;
        return true;
    }
    return false;
}

} // namespace QCARegulatory

#endif
