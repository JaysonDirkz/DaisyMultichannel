#pragma once
#ifndef DSY_SEED_CUSTOM_H
#define DSY_SEED_CUSTOM_H

#include "daisy_seed.h"

namespace daisy
{

class DaisySeedCustom : public DaisySeed
{
public:
    /** Constructor */
    DaisySeedCustom() {}
    /** Destructor */
    ~DaisySeedCustom() {}

    void Init(SaiHandle::Config sai_2_config, bool boost = false)
    {
            // Configure Seed first
            DaisySeed::Init(boost);

            // DaisySeed::StartLog(true);
            // DaisySeed::PrintLine("Init custom");

            // Then re-init audio, but with second SAI peripheral.
            InitAudio(sai_2_config);
    }

private:
    SaiHandle sai_2_handle_;

    void InitAudio(SaiHandle::Config sai_2_config)
    {
        sai_2_handle_.Init(sai_2_config);
        // DaisySeed::PrintLine("Gebeurt?");
        // DaisySeed::PrintLine(gebeurt);

        // Reinit Audio for _both_ codecs...
        AudioHandle::Config cfg;
        cfg.blocksize  = 48;
        cfg.samplerate = sai_2_config.sr;
        // cfg.postgain   = 0.5f;
        DaisySeed::audio_handle.Init(cfg, DaisySeed::AudioSaiHandle(), sai_2_handle_);
    }
};

} // namespace daisy

#endif