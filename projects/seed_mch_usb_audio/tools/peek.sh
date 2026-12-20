#!/bin/bash
# Read firmware state over SWD (ST-Link) while it runs (no halt). Addresses come from build/main.elf.
cd "$(dirname "$0")/.."
ELF=build/main.elf
syms=("uac::(anonymous namespace)::alt_out" "uac::(anonymous namespace)::alt_in"
      "uac::(anonymous namespace)::dbg_sof" "uac::(anonymous namespace)::dbg_send"
      "uac::(anonymous namespace)::dbg_datain" "uac::(anonymous namespace)::dbg_altin"
      "uac::(anonymous namespace)::in_stalls" "uac::(anonymous namespace)::dbg_fail"
      "uac::(anonymous namespace)::dbg_fail_idx"
      "clock_lock::(anonymous namespace)::audio_frames" "clock_lock::(anonymous namespace)::err"
      "clock_lock::(anonymous namespace)::ppm" "clock_lock::(anonymous namespace)::fracn"
      "clock_lock::(anonymous namespace)::good" "clock_lock::(anonymous namespace)::relocks")
args=(-f interface/stlink.cfg -f target/stm32h7x.cfg -c init)
names=()
nmout=$(arm-none-eabi-nm -C $ELF)
for s in "${syms[@]}"; do
  a=$(printf '%s\n' "$nmout" | awk -v s="$s" '{n=$3; for(i=4;i<=NF;i++) n=n" "$i; if(n==s){print $1; exit}}')
  [ -n "$a" ] && args+=(-c "mdw 0x$a 1") && names+=("${s##*::}")
done
regs=(40080808 DSTS 40080920 DIEPCTL1 40080928 DIEPINT1 40080930 DIEPTSIZ1 40080938 DTXFSTS1
      40080B20 DOEPCTL1 40080014 GINTSTS 40080018 GINTMSK)
for ((i=0;i<${#regs[@]};i+=2)); do args+=(-c "mdw 0x${regs[i]} 1"); names+=("${regs[i+1]}"); done
args+=(-c exit)
mapfile -t vals < <(timeout 20 openocd "${args[@]}" 2>&1 | tr -d '\r' | grep -E '^0x[0-9a-f]+: ' | awk '{print $2}')
for i in "${!names[@]}"; do printf '%-13s 0x%s\n' "${names[i]}" "${vals[i]}"; done
