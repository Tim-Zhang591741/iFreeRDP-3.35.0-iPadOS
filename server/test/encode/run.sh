#!/bin/bash
# 编译两版并在真显卡上比较输出，再测换编码器：run.sh 旧版提交
set -eu; cd "$(dirname "$0")/../.."; rm -rf t/enc; mkdir -p t/enc/v65; git -C source archive "$1" src data | tar x -C t/enc/v65
python3 test/encode/prepare.py source/src t/enc/new.c; python3 test/encode/prepare.py t/enc/v65/src t/enc/old.c
bash ../build.sh "$PWD" 'P=$(pkg-config --cflags --libs gio-2.0 ffnvcodec)
for v in new old; do d=source/src; x=; e=; [ $v = old ] && { d=t/enc/v65/src; [ ! -f $d/grd-rdp-strips.c ] || { x=$d/grd-rdp-strips.c; e=-DOLD; }; }
for t in compare replace; do gcc -O2 -g -w $e -Ibuild -Ibuild/src -I$d "-DHWACCEL=\"/work/t/enc/$v.c\"" -DGRD_DATA_DIR=\"'"$PWD"'/source/data\" -Wl,--unresolved-symbols=ignore-all -o t/enc/$t-$v test/encode/$t.c $d/grd-rdp-motion*.c $d/grd-rdp-picture-memory.c $d/grd-rdp-frame-governor.c $x $P -lm; done; done'
export GRD_RDP_AVC_KERNEL=${KERNEL:-$PWD/../deploy/avc.ptx}; ulimit -c 0
# 显卡驱动 620.85.02 会读刚销毁的编码器的内存（destroy-order.c 可复现）。旧版让那块内存留着，新版让它立刻还给系统，再去读就会崩溃
old() { env MALLOC_MMAP_MAX_=0 GRD_RDP_NVENC_PRESET=4 GRD_RDP_PICTURE_MEMORY=1 GRD_RDP_AV1=1 GRD_RDP_AV1_10BIT=1 GRD_RDP_HEVC=1 GRD_RDP_MOTION_HINTS=1 "$@"; }
new() { env MALLOC_MMAP_THRESHOLD_=131072 "$@"; }
one()
{
  a="$*"; n="t/enc/${a// /-}"
  { old t/enc/compare-old $a >"$n.old" 2>"$n.old.err" || echo "old $a rc=$?"; } &
  new t/enc/compare-new $a >"$n.new" 2>"$n.new.err" || echo "new $a rc=$?"
  wait
  if cmp -s "$n.old" "$n.new" && grep -q done "$n.new"; then echo "相同 $a：$(grep -c picture= "$n.new") 帧，总大小 $(grep -h total "$n.old.err" "$n.new.err" | cut -d= -f2 | tr '\n' ' ')"; else echo "不同 $a"; fi
}
codec() { for size in "2752 2064" "2560 1920"; do for rate in 3e6 60e6; do one $1 $size $rate; done; done; }
{ for mode in 0 1 2; do if new t/enc/replace-new $mode >t/enc/replace-$mode.log 2>&1; then echo "通过 换编码器场景 $mode"; else echo "失败 换编码器场景 $mode rc=$?"; fi; done; } >t/enc/result-replace &
for c in ${CODECS:-3 2 1 0}; do codec $c >t/enc/result-$c & [ $((c % 2)) = 1 ] || wait; done; wait
cat t/enc/result-*; ! grep -q "不同\|失败\|rc=" t/enc/result-*
