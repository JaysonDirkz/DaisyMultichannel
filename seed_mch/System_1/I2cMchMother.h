#pragma once
#ifndef I2C_MCH_MOTHER_H
#define I2C_MCH_MOTHER_H
#include "per/i2c.h"

struct I2cMchMother {
    struct DeviceRegister {
        uint8_t deviceAddress;
        uint8_t registerAddress;
        uint8_t registerData;
    };

    daisy::I2CHandle i2c_handle;

    I2cMchMother(){}
    ~I2cMchMother(){}

    void Init() {
        daisy::I2CHandle::Config i2c_config;
        i2c_config.periph           = daisy::I2CHandle::Config::Peripheral::I2C_1;
        i2c_config.mode             = daisy::I2CHandle::Config::Mode::I2C_MASTER;
        i2c_config.speed            = daisy::I2CHandle::Config::Speed::I2C_400KHZ;
        i2c_config.pin_config.sda   = daisy::seed::D12;
        i2c_config.pin_config.scl   = daisy::seed::D11;

        if ( i2c_handle.Init(i2c_config) != daisy::I2CHandle::Result::OK ) {
            // Iets ging fout.
        }

        // Ready
    }

    void Transmit(DeviceRegister* device_registers, size_t register_amount) {
        for ( size_t r = 0; r < register_amount; ++r )  {
            DeviceRegister reg = device_registers[r];

            i2c_handle.WriteDataAtAddress(
                reg.deviceAddress,
                reg.registerAddress,
                1,
                & reg.registerData,
                1,
                250
            );
        }
    }
};

#endif