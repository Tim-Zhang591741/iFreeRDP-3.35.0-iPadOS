#!/usr/bin/env bash
# 在真显卡上核对位移检测：结果必须与处理器版逐帧相同，最后按 60 fps 的节奏比较耗时。约 45 秒
set -eu; cd "$(dirname "$0")/.."
bash ../build.sh "$PWD" 'gcc -O2 -g -Wall -Wextra -Wno-unused-result -It -Isource/src -Itest test/motion-gpu.c test/motion-old.c source/src/grd-rdp-motion.c source/src/grd-rdp-motion-cuda.c $(pkg-config --cflags --libs glib-2.0 ffnvcodec) -ldl -lm -o t/tmg'
run() { t/tmg page.gray "$@" || echo "FAIL $* rc=$?"; }
{ for a in "1 500" "2 500" "3 500" "4 500"; do run $a & done; wait; for a in "11 400 2560 1920" "12 400 1366 1024" "13 400 1200 832" "14 400 816 1100"; do run $a & done; wait; run 21 1000 2752 2112 16000; } 2>&1 | tee t/motion-gpu.log
! grep -q FAIL t/motion-gpu.log
