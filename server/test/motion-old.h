#pragma once
#include "grd-rdp-motion.h"
void old_grd_rdp_motion_search_run (GrdRdpMotionSearch *search, const uint8_t *current, const uint8_t *last, uint32_t width, uint32_t height, GrdRdpMotionVector *vectors, GrdRdpMotionStats *stats);
