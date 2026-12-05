#ifndef UART_TX_FIFO_H
#define UART_TX_FIFO_H

#include "per/uart.h"
#include "JasonDSP.h"

namespace daisy {

struct UartTxFifo {
    enum class Result {
        OK,
        FINISHED,
        WRITING,
        BUSY,
        OUT_OF_TX_MEMORY
    };

    UartHandler* uart_handler_ptr;
    uint8_t* tx_fifo;
    size_t fifo_length;

    uint32_t write_index;
    uint32_t read_index;

    UartTxFifo() :
        write_index(0),
        read_index(0)
    {
    }
    ~UartTxFifo(){}

    void Init(UartHandler* uart_handle, uint8_t* buffer, size_t buffer_size) {
        uart_handler_ptr = uart_handle;
        tx_fifo = buffer;
        fifo_length = buffer_size;
        memset(tx_fifo, 0, fifo_length);
    }

    Result write() {
        if (read_index == write_index)
            return Result::FINISHED;

        if ( uart_handler_ptr->BlockingTransmit(&tx_fifo[read_index], 1, 1) == UartHandler::Result::OK ) {
            read_index = wrap <uint32_t> (read_index + 1, 0, fifo_length);
            return Result::WRITING;
        } else
            return Result::BUSY;
    }

    Result fill(uint8_t* data, uint32_t length) {
        uint32_t free_memory = wrap <uint32_t> (read_index - write_index, 1, fifo_length + 1);
        if (length >= free_memory)
            return Result::OUT_OF_TX_MEMORY;
        
        for (uint32_t n = 0; n < length; ++n) {
            tx_fifo[write_index] = data[n];
            write_index = wrap <uint32_t> (write_index + 1, 0, fifo_length);
        }
        return Result::OK;
    }
};

}

#endif