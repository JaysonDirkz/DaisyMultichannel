#ifndef AK4438_I2C_REGISTER_H
#define ADAU1979_I2C_REGISTER_H

struct AK4438_I2C_REGISTER {
    // 7-bit: since libDaisy v8 WriteDataAtAddress shifts the address itself
    enum DeviceAddress {
        CHAN_1_TO_8  = 0x10,
    };

    enum RegisterAddress {
        CONTROL_1         = 0x00,
        CONTROL_2,
        CONTROL_3,
        L1CH_ATT,
        R1CH_ATT,
        CONTROL_4,
        // -
        CONTROL_6         = 0x07,
        CONTROL_7,
        // -
        CONTROL_8         = 0x0A,
        CONTROL_9,
        CONTROL_10,
        CONTROL_11,
        CONTROL_12,
        L2CH_ATT,
        R2CH_ATT,
        L3CH_ATT,
        R3CH_ATT,
        L4CH_ATT,
        R4CH_ATT
    };
};

#endif