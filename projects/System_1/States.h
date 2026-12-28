#ifndef STATES_H
#define STATES_H

template <typename T, size_t MAX_CHANS = 128>
struct States {
private:
    T now[MAX_CHANS];
    T hist[MAX_CHANS];

    static size_t limit(size_t channel) {
        return channel < MAX_CHANS ? channel : MAX_CHANS - 1;
    }

public:
    static constexpr size_t amount = MAX_CHANS;

    States(){}
    ~States(){}

    void init() {
        for (size_t chan = 0; chan < MAX_CHANS; ++chan) {
            now[chan] = 0;
            hist[chan] = 0;
        }
    }

    void set(size_t channel, T val) {
        now[limit(channel)] = val;
    }

    T get(size_t channel) {
        return now[limit(channel)];
    }

    auto get_delta(size_t channel) { // not T: for bool a falling edge has to be -1
        return get(channel) - hist[limit(channel)];
    }

    bool get_change(size_t channel) {
        return get_delta(channel) != 0;
    }

    bool get_rising(size_t channel) {
        return get_delta(channel) > 0;
    }

    bool get_falling(size_t channel) {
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