/* 位移检测的处理器版对照实现：grd-rdp-motion-cuda.h 的全部函数，显存指针就是内存指针 */
#pragma once
#include "grd-rdp-motion-cuda.h"
extern int motion_cpu_alive, motion_cpu_fail, motion_cpu_frames;
/* 直接比较内存里的两帧 */
void motion_cpu_search (GrdRdpMotionSearch *search, const uint8_t *current, const uint8_t *last, uint32_t width, uint32_t height, GrdRdpMotionVector *vectors, GrdRdpMotionStats *stats);
