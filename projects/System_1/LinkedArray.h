#ifndef LINKED_ARRAY_H
#define LINKED_ARRAY_H

struct Array {
    uint8_t* data;
    size_t length;
};

typedef RingBuffer<Array, sizeof(dma_rx_buffer)> RingBuffer_t;
RingBuffer_t ring_buf_rx:

static void rx_idle_callback(
    uint8_t* data,
    size_t length,
    void* void_ring_rx,
    UartHandler::Result result
) {
    if (result == UartHandler::Result::OK ) {
        auto* ring_rx = static_cast<Midi::RingBuffer_t*> (void_ring_rx);
        Array array = {data, length};
        ring_rx->Overwrite(array);

        // hw.PrintLine("c ok");
    } else {
        // hw.PrintLine("c er");
    }
}

#endif