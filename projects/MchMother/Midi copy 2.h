#ifndef MIDI_H
#define MIDI_H

#include "per/uart.h"
#include "UartTxFifo.h"

namespace daisy {

struct Midi {
    static const uint16_t system_exclusive_max_size = 256;

    struct Config {
        enum class Peripheral
        {
            USART_1,
            USART_2,
            USART_3,
            UART_4,
            UART_5,
            USART_6,
            UART_7,
            UART_8,
            LPUART_1,
        } periph;

        dsy_gpio_pin tx;
        dsy_gpio_pin rx;
    };

    enum class InitResult {
        OK,
        ERROR,
    };

    enum class TxResult {
        OK,
        ERROR,
        TYPE_ERROR,
        NULL_MESSAGE,
        SYS_EX_START_ERROR,
        SYS_EX_END_ERROR,
        NON_EXISTENT_TYPE,
        DATA_HIGHER_THAN_127,
        NOT_CHANNEL_TYPE,
        NOT_SYSTEM_TYPE,
        CHANNEL_ZERO_OR_ABOVE_16,
    };

    enum class RxResult {
        OK,
        NO_DATA,
        BUSY,
        SYS_EX_TOO_LONG,
        BUFFER_END
    };

    enum class Type {
        NoteOff             = 0x80,
        NoteOn              = 0x90,
        PolyAftertouch      = 0xA0,
        ControlChange       = 0xB0,
        ProgramChange       = 0xC0,
        ChannelAftertouch   = 0xD0,
        PitchBend           = 0xE0,
        SysExStart          = 0xF0,
        TimeCode            = 0xF1,
        SongPosition        = 0xF2,
        SongSelect          = 0xF3,
        RESERVED_F4         = 0xF4,
        RESERVED_F5         = 0xF5,
        TuneRequest         = 0xF6,
        SysExEnd            = 0xF7,
        ClockTick           = 0xF8,
        RESERVED_F9         = 0xF9,
        ClockStart          = 0xFA,
        ClockContinue       = 0xFB,
        ClockStop           = 0xFC,
        RESERVED_FD         = 0xFD,
        ActiveSensing       = 0xFE,
        SystemReset         = 0xFF
    };

    struct Received {
        Type type;

        uint8_t channel;
        uint8_t data_1;
        uint8_t data_2;

        uint8_t data[system_exclusive_max_size];
        uint8_t sys_ex_end_index;

        Received() :
            type(Type::NoteOff),
            channel(0),
            data_1(0),
            data_2(0),
            sys_ex_end_index(0)
            {
            memset(data, 0, system_exclusive_max_size);
        }

        ~Received(){}
    };
    
    UartHandler uart_handler;
    uint16_t write_counter;
    Received received;

    // uint8_t tx_data[system_exclusive_max_size + 1];
    // UartTxFifo tx;
    RingBuffer <uint8_t, system_exclusive_max_size> buff_receive;
    RingBuffer <uint8_t, system_exclusive_max_size> buff_transmit;
    
    Midi():
        write_counter(0)
        {    
    }
    ~Midi() {}

    InitResult Init(Config midi_config) {
        // tx.Init(&uart_handler, tx_data, sizeof(tx_data));

        UartHandler::Config uart_config;

        uart_config.periph = (UartHandler::Config::Peripheral)midi_config.periph;
        uart_config.pin_config.tx = midi_config.tx;
        uart_config.pin_config.rx = midi_config.rx;
        uart_config.mode = UartHandler::Config::Mode::TX_RX;

        if ( uart_handler.Init(uart_config) == UartHandler::Result::OK )
            return InitResult::OK;
        else
            return InitResult::ERROR;
        
        buff_receive.Init();
        buff_transmit.Init();
    }

    RxResult process() {
        // uint8_t buff_rx = 0;
        // while ( uart_handler.BlockingReceive(&buff_rx, 1, 1) == UartHandler::Result::OK ) {
        //     if ( buff_receive.writable() )
        //         buff_receive.Overwrite(buff_rx);
        // }
        RxResult rx_result = read();

        if (buff_transmit.readable()) {
            uint8_t buff_tx = buff_transmit.ImmediateRead();
            uart_handler.BlockingTransmit(&buff_tx, 1, 1);
        }

        return rx_result;
    }

    TxResult send(uint8_t* message, const size_t length) {
        if ( message == NULL )
            return TxResult::NULL_MESSAGE;
        
        if ( message[0] < 0x80 )
            return TxResult::NON_EXISTENT_TYPE;
        
            
        // if ( tx.fill(message, length) == UartTxFifo::Result::OK ) {
        // if ( uart_handler.BlockingTransmit(message, length, 100) == UartHandler::Result::OK ) {
        if ( buff_transmit.writable() >= length ) {
            for (size_t i = 0; i < length; ++i) {
                buff_transmit.Write(message[i]);
            }
            return TxResult::OK;
        } else
            return TxResult::ERROR;
    }

    TxResult sendChannel(Type type, uint8_t channel, uint8_t data_1, uint8_t data_2) {
        if ( (uint8_t)type >= 0xF0 )
            return TxResult::NOT_CHANNEL_TYPE;
        
        --channel;
        if (channel > 15)
            return TxResult::CHANNEL_ZERO_OR_ABOVE_16;
        
        if (data_1 > 127 || data_2 > 127)
            return TxResult::DATA_HIGHER_THAN_127;
        
        uint8_t status = (uint8_t)type | channel;
        const size_t length = 3;
        uint8_t message[length] = {status, data_1, data_2};
        send(message, length);
    }

    TxResult sendSystem(Type type, uint8_t data_1 = 0, uint8_t data_2 = 0) {
        if ( (uint8_t)type < 0xF0 )
            return TxResult::NOT_SYSTEM_TYPE;
        
        switch (type) {
            case Type::RESERVED_F4:
            case Type::RESERVED_F5:
            case Type::RESERVED_F9:
            case Type::RESERVED_FD: return TxResult::TYPE_ERROR;
            default: break;
        }
        
        size_t length;
        switch (type) {
            case Type::SongPosition:    length = 3; break;
            case Type::SongSelect:
            case Type::TimeCode:        length = 2; break;
            default:                    length = 1; break;
        }

        if (data_1 > 127 || data_2 > 127)
            return TxResult::DATA_HIGHER_THAN_127;

        uint8_t data[3] = {(uint8_t)type, data_1, data_2};
        send(data, length);
    }

    TxResult sendSysEx(uint8_t* message, const size_t length) {
        if ( message == NULL )
            return TxResult::NULL_MESSAGE;

        if ( message[0] != (uint8_t)Type::SysExStart )
            return TxResult::SYS_EX_START_ERROR;
        
        if ( message[length - 1] != (uint8_t)Type::SysExEnd )
            return TxResult::SYS_EX_END_ERROR;
        
        for (size_t i = 1; i < (length - 1); ++i)
            if (message[i] > 127)
                return TxResult::DATA_HIGHER_THAN_127;

        return send(message, length);
    }

    RxResult read() {
        // ---Direct from UART receive.
        uint8_t byte_in = 0;
        while ( uart_handler.BlockingReceive(&byte_in, 1, 1) == UartHandler::Result::OK ) {
            bool got_statusbyte = byte_in & 0x80;
            bool got_sys_ex_end = byte_in == (uint8_t)Type::SysExEnd;
            if (got_statusbyte && ! got_sys_ex_end)
                write_counter = 0;
            
            received.data[write_counter] = byte_in;

            uint8_t status_byte         = received.data[0];
            received.type               = (Type)(status_byte & (status_byte < 0xF0 ? 0xF0 : 0xFF));
            received.channel            = status_byte & (status_byte < 0xF0 ? 0x0F : 0x00);
            received.data_1             = received.data[1];
            received.data_2             = received.data[2];
            received.sys_ex_end_index   = write_counter;

            bool received_last_byte = write_counter == amount_of_databytes(received.type);
            
            if (received_last_byte || got_sys_ex_end)
                return RxResult::OK;

            ++write_counter;

            if (write_counter >= system_exclusive_max_size) {
                write_counter = 0;
    
                if (status_byte == (uint8_t)Type::SysExStart)
                    return RxResult::SYS_EX_TOO_LONG;
                
                return RxResult::BUFFER_END;
            }
        }
        // ---end
        
        // ---Via ringbuffer.
        // if ( buff_receive.readable() == false )
        //     return RxResult::NO_DATA;
        // uint8_t byte_in = buff_receive.ImmediateRead();
        // ---end
        return RxResult::NO_DATA;
    }

    private:
    int8_t amount_of_databytes(Type type) {
        switch (type) {
        case Type::NoteOff:            return 2;
        case Type::NoteOn:             return 2;
        case Type::PolyAftertouch:     return 2;
        case Type::ControlChange:      return 2;
        case Type::ProgramChange:      return 1;
        case Type::ChannelAftertouch:  return 1;
        case Type::PitchBend:          return 2;
        case Type::SysExStart:         return -1;
        case Type::TimeCode:           return 1;
        case Type::SongPosition:       return 2;
        case Type::SongSelect:         return 1;
        case Type::TuneRequest:        return 0;
        case Type::SysExEnd:           return 0;
        case Type::ClockTick:          return 0;
        case Type::ClockStart:         return 0;
        case Type::ClockContinue:      return 0;
        case Type::ClockStop:          return 0;
        case Type::ActiveSensing:      return 0;
        case Type::SystemReset:        return 0;
        default:                       return -1;
        }
    }
};

}

#endif