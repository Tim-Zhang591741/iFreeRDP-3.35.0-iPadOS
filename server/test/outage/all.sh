#!/usr/bin/env bash
# 断网和重连测试，约 1 分钟：all.sh iPad端源码目录。断网时长（秒）可用 CUTS 指定
set -eu; ios=$(cd "$1/client/iOS/FreeRDP" && pwd); cd "$(dirname "$0")"; mkdir -p out; cp "$ios"/ios_outage.[ch] .
bash ../../../build.sh "$PWD" 'gcc -w -O2 client.c -o client $(pkg-config --cflags --libs freerdp3 freerdp-client3 winpr3)'; rm ios_outage.[ch]
one() { n=t-$1-$2-$3; rm -rf "out/$n"; if [ "$1" = yes ]; then export WATCH=1; fi; printf 'w %d\n' $(($2 * 1000 + 12000)) | SHIFT=0.$(($3 * 31)) DELAY=16 CUT=$2 LOGF=$PWD/out/$n/log APP=ticker.py bash run.sh "$n" 17 1 extend >/dev/null 2>&1 || true; }
rm -rf out/t-*; export KA=1
for c in ${CUTS:-3 6 12 20}; do for i in 1 2; do one no $c $i & one yes $c $i & done; done
gone=(); for g in 1 5; do bash gone.sh gone-$g "$PWD/../../build/src/gnome-remote-desktop-daemon" $g >out/gone-$g.txt & done; wait
echo "no 是没有 iPad 端判断，yes 是有。时间从网络恢复算起，单位秒"; python3 smooth.py t; cat out/gone-*.txt
