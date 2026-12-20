#!/bin/bash
# Read libDaisy UsbAudio state over SWD (ST-Link) while it runs (no halt). Addresses come from build/main.elf.
cd "$(dirname "$0")/.."
ELF=build/main.elf
syms=("(anonymous namespace)::alt_out" "(anonymous namespace)::alt_in" "(anonymous namespace)::in_stalls"
      "(anonymous namespace)::clk::audio_frames" "(anonymous namespace)::clk::err"
      "(anonymous namespace)::clk::ppm" "(anonymous namespace)::clk::fracn"
      "(anonymous namespace)::clk::good" "(anonymous namespace)::clk::relocks")
args=(-f interface/stlink.cfg -f target/stm32h7x.cfg -c init)
names=()
nmout=$(arm-none-eabi-nm -C $ELF)
addr() { printf '%s\n' "$nmout" | awk -v s="$1" '{n=$3; for(i=4;i<=NF;i++) n=n" "$i; if(n==s){print $1; exit}}'; }
for s in "${syms[@]}"; do
  a=$(addr "$s")
  [ -n "$a" ] && args+=(-c "mdw 0x$a 1") && names+=("${s##*::}")
done
# FIFO counters. Fifo = int16 buf[512*8] (8192 B), then ch, w, r, underruns.
for f in out_fifo in_fifo; do
  a=$(addr "(anonymous namespace)::$f")
  [ -z "$a" ] && continue
  for k in w:0x2004 r:0x2008 underruns:0x200C; do
    args+=(-c "mdw 0x$(printf '%x' $((0x$a + ${k#*:}))) 1"); names+=("${f}.${k%%:*}")
  done
done
regs=(40080808 DSTS 40080920 DIEPCTL1 40080928 DIEPINT1 40080930 DIEPTSIZ1 40080938 DTXFSTS1
      40080B20 DOEPCTL1 40080014 GINTSTS 40080018 GINTMSK)
for ((i=0;i<${#regs[@]};i+=2)); do args+=(-c "mdw 0x${regs[i]} 1"); names+=("${regs[i+1]}"); done
args+=(-c exit)
mapfile -t vals < <(timeout 20 openocd "${args[@]}" 2>&1 | tr -d '\r' | grep -E '^0x[0-9a-f]+: ' | awk '{print $2}')
for i in "${!names[@]}"; do printf '%-18s 0x%s\n' "${names[i]}" "${vals[i]}"; done
