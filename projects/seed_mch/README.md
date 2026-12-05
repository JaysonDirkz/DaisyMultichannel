# seed_mch

## Author

<!-- Jason -->

## Description

<!-- Multichannel for seed. -->

Doel:
* Multikanaals audio op Daisy Seed.

Opmerkingen:
* interleaved callback hoef je niet te ondersteunen

Code layout

daisy init():
    -> configure audio()
        -> set sai configs
        -> codec inits
        -> sai init()
            -> init buffer states en neem sai config over
            -> schrijf naar hal_sai waardes aan de hand van sai config
                * voeg toe enum aantal kanalen
            -> hal sai init()
        -> set audio configs
        -> audio init()
            -> neem audio config over
            -> neem sai handle over
            -> DMA audio buffer pointer koppelen aan locale audio buffer
    -> set callback rate

daisy start audio():
    -> audio handle start()
        -> sai 1 en 2 start dma()
            -> doorgegeven audio buffers aan lokale sai buffers koppelen
            -> neem totale bufferlengte voor 1 frame over (blocksize * kanalen * 2)
            -> doorgegeven pointer voor internal callback koppelen
            -> koppel lokale sai handle en audio buffers aan HAL sai dma recievers/transmitters()
        -> koppel doorgegeven audio callback aan locale callback pointer


daisy audio callback()
onstaat uit:
    interne callback()
        rx
        -> deinterleaved audio uit de buffers (1 buffer voor elke sai rx subblock)
        -> schrijf naar de buffer voor de-interleaved audio
        -> audio callback()
