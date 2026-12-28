#ifndef ADAU1979_I2C_REGISTER_H
#define ADAU1979_I2C_REGISTER_H

struct ADAU1979_I2C_REGISTER {
    // 7-bit: since libDaisy v8 WriteDataAtAddress shifts the address itself
    enum DeviceAddress {
        CHAN_1_TO_4  = 0x11,
        CHAN_5_TO_8  = 0x31,
    };

    enum RegisterAddress {
        M_POWER         = 0x00,
        PLL_CONTROL,
        // RESERVED,
        // RESERVED,
        BLOCK_POWER_SAI = 0x04,
        SAI_CTRL0,
        SAI_CTRL1,
        SAI_CMAP12,
        SAI_CMAP34,
        SAI_OVERTEMP,
        POSTADC_GAIN1,
        POSTADC_GAIN2,
        POSTADC_GAIN3,
        POSTADC_GAIN4,
        MISC_CONTROL,
        // RESERVED,
        // RESERVED,
        // RESERVED,
        // RESERVED,
        // RESERVED,
        // RESERVED,
        // RESERVED,
        // RESERVED,
        // RESERVED,
        // RESERVED,
        ASDC_CLIP       = 0x19,
        DC_HPF_CAL      = 0x1A
    };
};

#endif