#ifndef JasonDSP_h
#define JasonDSP_h

#if defined(_AVR_)
#include <cmath>
#endif

template <typename data = int8_t> // data can be anything
struct Change {
    data hist;

    Change(data init = 0): hist(init) {}

    bool operator()(data in) {
        bool out = in != hist;
        hist = in;
        return out;
    }
};

template <typename data = int8_t> // data has to be signed
struct Delta {
    data hist;

    Delta(data init = 0): hist(init) {}

    inline data operator()(data in) {
        data delta = in - hist;
        hist = in;
        return delta;
    }
};

template <typename data = int8_t> // data has to be signed
struct DeltaThreshold {
    data hist;

    DeltaThreshold(data init = 0): hist(init) {}

    inline data operator()(data in, data threshold) {
        data delta = in - hist;
        if ( abs(delta) >= threshold ) {
            hist = in;
            return delta;
        }
        return 0;
    }
};

/** quick fp clamp
*/
inline float fclamp(float in, float min, float max)
{
    return fmin(fmax(in, min), max);
}

float morph(float morph, float* inputs, uint16_t amount) {
    float out = 0.f;
    morph = fclamp(morph, 0.f, 1.f);
    morph *= amount;
    morph += 1.f;

    for (uint16_t n = 0; n < amount; ++n ) {
        float gain = morph - n;
        gain = fclamp(gain, 0.f, 2.f);
        gain = gain > 1.f ? 2.f - gain : gain; // fold: up to 1 and down again

        out += inputs[n] * gain;
    }

    return out;
}

/* Original code for fastlog2f by Dr. Paul Beckmann from the ARM community forum, adapted from the CMSIS-DSP library
About 25% performance increase over std::log10f
*/
inline float fastlog2f(float f)
{
    float frac;
    int   exp;
    frac = frexpf(fabsf(f), &exp);
    f    = 1.23149591368684f;
    f *= frac;
    f += -4.11852516267426f;
    f *= frac;
    f += 6.02197014179219f;
    f *= frac;
    f += -3.13396450166353f;
    f += exp;
    return (f);
}

inline float fastlog10f(float f)
{
    return fastlog2f(f) * 0.3010299956639812f;
}

/** From http://openaudio.blogspot.com/2017/02/faster-log10-and-pow.html
No approximation, pow10f(x) gives a 90% speed increase over powf(10.f, x)
*/
inline float pow10f(float f)
{
    return expf(2.302585092994046f * f);
}

inline float atodb(float in) {
	return float((in <= 0.) ? -999. : (20. * fastlog10f(in)));
}

inline float dbtoa(float in) {
	return float(pow10f(in * 0.05));
}

inline float mstosamps(float ms, float samplerate) {
	return float(samplerate * ms * 0.001f);
}

inline float sampstoms(float s, float samplerate) {
	return float(1000.f * s / samplerate);
}

inline float interpolate(float f, float a, float b) {
    f = fclamp(f, 0.f, 1.f);
    return a + (b - a) * f;
}

int16_t lowpass_int16(int16_t in, int16_t* hist, int16_t coeff_14bit) {
    int32_t out = *hist;
    out = out + int32_t(in - out) * coeff_14bit / 16383;
    *hist = out;
    return out;
}

struct Lowpass {
    float out;

    Lowpass(float init = 0.f) : out(init) {}

    inline float operator() (float in, float coeff) {
        out += (in - out) * fclamp(coeff, 0.f, 1.f);
        return out;
    }
};

template <typename ticks = size_t> // ticks has to be unsigned
struct PulseDelay {
    ticks ticks_zero;
    bool out;

    PulseDelay(ticks init = 0):
        ticks_zero(init),
        out(0)
    {}

    inline bool operator()(bool in_logic, ticks in_ticks_delay, ticks in_ticks_now) {
        if ( in_logic ) ticks_zero = in_ticks_now;
        ticks ticks_difference = in_ticks_now - ticks_zero;
        if ( in_logic || out ) out = ticks_difference < in_ticks_delay;
        return out;
    }
};

template <typename data = int8_t, typename ticks = size_t> // data can be anything, ticks has to be unsigned
struct ChangeDebounce {
    data out;//hist
    ticks ticks_zero;
    bool blocking;
    bool updating; // triggers when updated

    ChangeDebounce(data init_in = 0, ticks init_ticks = 0):
        out(init_in),
        ticks_zero(init_ticks),
        blocking(0),
        updating(0)
        {}

    data operator()(data in, ticks in_ticks_delay, ticks in_ticks_now) {
        bool change = in != out;

        ticks ticks_difference = in_ticks_now - ticks_zero;
        if ( blocking ) blocking = ticks_difference < in_ticks_delay;

        updating = !blocking && change;
        if ( updating ) {
            ticks_zero = in_ticks_now; // delay starts.
            out = in;
            blocking = 1;
        }

        return out;
    }
};

template <size_t init_size, typename data = int8_t>
struct Array {
    data array[init_size];
    const size_t size = init_size;

    // Returns the adress. Used for iteration in For Each loop -> for ( int val : array )
    data* begin() {return array;}
    data* end() {return array + size;}

    Array(data init) {
        for ( size_t i = 0; i < init_size; ++i )
            array[i] = init;
    }

    Array(data init[init_size]) {
        for ( size_t i = 0; i < init_size; ++i )
            array[i] = init[i];
    }

    inline data &operator[](size_t index) {
        return array[index];
    }

    inline const data &operator[](size_t index) const {
        return array[index];
    }

    inline data &operator()(size_t index) { // safe access
        return array[index >= size ? 0 : index];
    }

    inline const data &operator()(size_t index) const { // safe access
        return array[index >= size ? 0 : index];
    }
};

template <size_t buf_size>
struct Average {
    const float max_int32 = 2147483647.f;
    const float reciprocal_max_int32 = 1.f / max_int32;

    int buffer[buf_size];

    size_t ptr;
    int64_t total;

    void init() {
        memset(buffer, 0, buf_size * sizeof(buffer[0]));

        ptr = 0;
        total = 0;
    }

    inline float operator() (float in) {
        int in_int = (int)(in * max_int32);

        total += in_int - buffer[ptr];
        buffer[ptr] = in_int;

        ptr += ptr == 0 ? (buf_size-1) : -1;

        return (float)(total / buf_size) * reciprocal_max_int32;
    }
};

struct Slide {
    float out;
    float up_coeff;
    float down_coeff;

    void init(float up_ms, float down_ms, float samplerate) {
        out = 0.f;
        control(up_ms, down_ms, samplerate);
    }

    void control(float up_ms, float down_ms, float samplerate) {
        up_coeff = 1000.f / (up_ms * samplerate);
        down_coeff = 1000.f / (down_ms * samplerate);
    }

    inline float operator() (float in) {
        auto coeff = in > out ? up_coeff : down_coeff;
        out += (in - out) * fclamp(coeff, 0.f, 1.f); // lowpass filter
        return out;
    }
};

struct Step {
    int step;
    int last_step;

    Step (int step_length) :
        step(0),
        last_step(step_length - 1)
    {}

    int operator() () {
        step -= step >= last_step ? last_step : -1;
        return step;
    }
};

template <typename tick_t>
struct Clock {
    tick_t tick_zero;

    Clock(tick_t init_tick_zero = 0) {
        init(init_tick_zero);
    }

    void init(tick_t init_tick_zero = 0) {
        tick_zero = init_tick_zero;
    }

    bool operator() (bool retrigger, tick_t tick_threshold, tick_t tick_now) {
        tick_t tick_difference = tick_now - tick_zero;
        bool trigger = retrigger || (tick_difference >= tick_threshold);
        tick_zero = trigger ? tick_now : tick_zero;
        return trigger;
    }
};

template <typename data_t>
data_t wrap(data_t in, const data_t min, const data_t max) {
    while(in < min) {
        in = in + (max - min);
    }

    while(in >= max) {
        in = in - (max - min);
    }

    return in;
}

template <typename data_t>
data_t wrap_max(data_t in, const data_t max) {
    if(in >= max) {
        in = in - max;
    }

    return in;
}

template <typename data_t>
data_t wrap_max_reverse(data_t in, const data_t max) {
    if(in < 0) {
        in = in + max;
    }

    return in;
}

#endif