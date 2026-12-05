#ifndef STATES_H
#define STATES_H

template <typename T, size_t MAX_CHANS = 128>
struct States {
private:
    T now[MAX_CHANS];
    T hist[MAX_CHANS];

public:
    const size_t amount;
    const size_t last_chan;

    States(){}
    ~States(){}

    void init() {
        amount = MAX_CHANS;
        last_chan = MAX_CHANS - 1;

        for (size_t chan = 0; chan < MAX_CHANS; ++chan) {
            now[chan] = 0;
            hist[chan] = 0;
        }
    }

    void set(size_t channel, T val) {
        now[min(channel, last_chan)] = val;
    }

    void get(size_t channel) {
        return now[min(channel, last_chan)];
    }

    T get_delta(size_t channel) {
        return get(channel) - hist[min(channel, last_chan)];
    }

    T get_change(size_t channel) {
        return get_delta(channel) != 0;
    }

    void get_rising(size_t channel) {
        return get_delta(channel) > 0;
    }

    void get_falling(size_t channel) {
        return get_delta(channel) < 0;
    }

    // Run at the end of your control loop.
    void process() {
        for (size_t chan = 0; chan < MAX_CHANS; ++chan) {
            hist[chan] = now[chan];
        }
    }
};

#endif