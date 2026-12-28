#include "motion-cpu.h"
#include <stdlib.h>
#include <string.h>
#define N_LINE (2 * GRD_RDP_MOTION_MAX_X + 1)
#define SADS (GRD_RDP_MOTION_MAX_PROBES * (GRD_RDP_MOTION_MAX_GIVEN_VECTORS + N_LINE))
struct _GrdRdpMotionCuda
{
  int w, h, cols, n; const uint8_t *cur, *ref; uint8_t *frames[2], *pictures[GRD_RDP_MAX_REMEMBERED_PICTURES]; uint32_t current; gboolean has_last;
  uint32_t *blocks; uint16_t *sads, *costs; uint8_t rows[GRD_RDP_MOTION_MAX_PROBES * 64];
};
int motion_cpu_alive, motion_cpu_fail, motion_cpu_frames;

static uint32_t sad (const uint8_t *a, const uint8_t *b, int stride, int w, int h, int step)
{ uint32_t s = 0; for (int y = 0; y < h; y += step) for (int x = 0; x < w; x++) s += abs (a[(size_t) y * stride + x] - b[(size_t) y * stride + x]); return s; }
/* 每 8 个像素的差异最多算 64 */
static uint32_t block_cost (const uint8_t *a, const uint8_t *b, int stride, int w)
{ uint32_t s = 0; for (int y = 0; y < 32; y += 2) for (int x = 0; x < w; x += 8) s += MIN (sad (a + (size_t) y * stride + x, b + (size_t) y * stride + x, stride, 8, 1, 1), 64); return s; }
/* 每隔一行比较；有变化而比较的行恰好相同时，按没有变化算 */
static const uint32_t *get_blocks (void *data)
{
  GrdRdpMotionCuda *m = data;
  for (int i = 0; i < m->n; i++)
    {
      int x = i % m->cols * 32, y = i / m->cols * 32, w = MIN (32, m->w - x); const uint8_t *c = m->cur + (size_t) y * m->w + x, *l = m->ref + (size_t) y * m->w + x; uint32_t cost = block_cost (c, l, m->w, w), across = 0, down = 0;
      if (cost && w == 32) for (int r = 8; r < 24; r += 2) { const uint8_t *p = c + (size_t) r * m->w; across += sad (p, p + 1, m->w, 32, 1, 1); down += sad (p, p + 3 * m->w, m->w, 32, 1, 1); }
      m->blocks[i] = cost ? cost | MIN (across, down) << 16 : 0;
    }
  return m->blocks;
}
static uint16_t probe_sad (GrdRdpMotionCuda *m, const GrdRdpMotionProbe *p, int vx, int vy)
{
  int x = p->x + vx, y = p->y + vy;
  if (x < 0 || y < 0 || x + 32 > m->w || y + 16 > m->h) return UINT16_MAX;
  return MIN (sad (m->cur + (size_t) p->y * m->w + p->x, m->ref + (size_t) y * m->w + x, m->w, 32, 16, 1), UINT16_MAX);
}
static const uint16_t *compare_probes (void *data, const GrdRdpMotionProbe *p, uint32_t n, const GrdRdpMotionVector *given, uint32_t n_given, GrdRdpMotionLine line)
{
  GrdRdpMotionCuda *m = data; uint16_t *o = m->sads; int d = line == GRD_RDP_MOTION_LINE_VERTICAL ? GRD_RDP_MOTION_MAX_Y : line == GRD_RDP_MOTION_LINE_HORIZONTAL ? GRD_RDP_MOTION_MAX_X : -1;
  g_assert (n && n <= GRD_RDP_MOTION_MAX_PROBES && n_given <= GRD_RDP_MOTION_MAX_GIVEN_VECTORS);
  for (; n--; p++)
    {
      for (uint32_t i = 0; i < n_given; i++) *o++ = probe_sad (m, p, given[i].x, given[i].y);
      for (int i = -d; i <= d; i++) *o++ = line == GRD_RDP_MOTION_LINE_VERTICAL ? probe_sad (m, p, 0, i) : probe_sad (m, p, i, 0);
    }
  return m->sads;
}
static const uint8_t *get_probe_rows (void *data, const GrdRdpMotionProbe *p, uint32_t n)
{ GrdRdpMotionCuda *m = data; for (uint32_t i = 0; i < n; i++) for (int k = 0; k < 2; k++) memcpy (m->rows + i * 64 + k * 32, m->cur + (size_t) (p[i].y + 4 + 8 * k) * m->w + p[i].x, 32); return m->rows; }
static bool search_area (void *data, const GrdRdpMotionProbe *p, uint32_t n, uint32_t probe, uint32_t n_needed, const GrdRdpMotionMark marks[GRD_RDP_MOTION_N_MARKS], const GrdRdpMotionArea *a, uint32_t *place)
{
  GrdRdpMotionCuda *m = data; *place = UINT32_MAX;
  for (uint32_t r = 0; r < a->n_rows; r++)
    for (uint32_t c = 0; c < a->n_columns; c++)
      {
        int y = a->center_y + (r % 2 ? -(int) (r + 1) / 2 : (int) r / 2), x = a->min_x + c, k; uint32_t good = 0;
        if (y < 0 || y + 16 > m->h) break;
        for (k = 0; k < GRD_RDP_MOTION_N_MARKS; k++) if (m->ref[(size_t) (y + marks[k].y) * m->w + x + marks[k].x] != marks[k].brightness) break;
        if (k < GRD_RDP_MOTION_N_MARKS || probe_sad (m, &p[probe], x - p[probe].x, y - p[probe].y) >= p[probe].matched_sad) continue;
        for (uint32_t i = 0; i < n; i++) good += probe_sad (m, &p[i], x - p[probe].x, y - p[probe].y) < p[i].matched_sad;
        if (good >= n_needed) { *place = r * a->n_columns + c; return true; }
      }
  return true;
}
static const uint16_t *get_costs (void *data, const GrdRdpMotionVector *v, uint32_t n)
{
  GrdRdpMotionCuda *m = data; g_assert (n <= GRD_RDP_MOTION_MAX_CANDIDATES);
  for (uint32_t k = 0; k < n; k++) for (int i = 0; i < m->n; i++)
    {
      int x = i % m->cols * 32, y = i / m->cols * 32, w = MIN (32, m->w - x), rx = x + v[k].x, ry = y + v[k].y;
      m->costs[k * m->n + i] = rx < 0 || ry < 0 || rx + w > m->w || ry + 32 > m->h ? UINT16_MAX : block_cost (m->cur + (size_t) y * m->w + x, m->ref + (size_t) ry * m->w + rx, m->w, w);
    }
  return m->costs;
}
const GrdRdpMotionBackend grd_rdp_motion_cuda_backend = { get_blocks, compare_probes, get_probe_rows, search_area, get_costs };

GrdRdpMotionCuda *grd_rdp_motion_cuda_new (CudaFunctions *cf, const GrdRdpMotionCudaKernels *k, uint32_t w, uint32_t h)
{
  GrdRdpMotionCuda *m; (void) cf; (void) k;
  if (motion_cpu_fail) return NULL;
  m = g_new0 (GrdRdpMotionCuda, 1); m->w = w; m->h = h; m->cols = (w + 31) / 32; m->n = m->cols * (h / 32); motion_cpu_alive++;
  for (int i = 0; i < 2; i++) m->frames[i] = g_malloc0 ((size_t) w * h);
  m->blocks = g_new (uint32_t, m->n); m->costs = g_new (uint16_t, m->n * GRD_RDP_MOTION_MAX_CANDIDATES); m->sads = g_new (uint16_t, SADS); return m;
}
void grd_rdp_motion_cuda_free (GrdRdpMotionCuda *m)
{ for (int i = 0; i < 2; i++) g_free (m->frames[i]); for (int i = 0; i < GRD_RDP_MAX_REMEMBERED_PICTURES; i++) g_free (m->pictures[i]); g_free (m->blocks); g_free (m->costs); g_free (m->sads); g_free (m); motion_cpu_alive--; }
gboolean grd_rdp_motion_cuda_take_frame (GrdRdpMotionCuda *m, CUdeviceptr luma, CUstream st)
{ (void) st; motion_cpu_frames++; memcpy (m->frames[m->current], (void *) luma, (size_t) m->w * m->h); m->cur = m->frames[m->current]; m->ref = m->frames[!m->current]; return TRUE; }
void grd_rdp_motion_cuda_finish_frame (GrdRdpMotionCuda *m) { m->current = !m->current; m->has_last = TRUE; }
gboolean grd_rdp_motion_cuda_has_last_frame (GrdRdpMotionCuda *m) { return m->has_last; }
void grd_rdp_motion_cuda_use_picture (GrdRdpMotionCuda *m, int i) { g_assert (m->pictures[i]); m->ref = m->pictures[i]; }
gboolean grd_rdp_motion_cuda_store_picture (GrdRdpMotionCuda *m, int i)
{ if (!m->pictures[i]) m->pictures[i] = g_malloc ((size_t) m->w * m->h); memcpy (m->pictures[i], m->cur, (size_t) m->w * m->h); return TRUE; }
gboolean grd_rdp_motion_cuda_compare_pictures (GrdRdpMotionCuda *m, uint32_t counts[GRD_RDP_MAX_REMEMBERED_PICTURES])
{
  for (int i = 0; i < GRD_RDP_MAX_REMEMBERED_PICTURES; i++)
    {
      counts[i] = m->pictures[i] ? 0 : UINT32_MAX; if (!m->pictures[i]) continue;
      for (int b = 0; b < m->n; b++) { int x = b % m->cols * 32, y = b / m->cols * 32, d = 0; for (int r = 3; r < 32; r += 8) { size_t o = (size_t) (y + r) * m->w + x; d |= memcmp (m->cur + o, m->pictures[i] + o, MIN (32, m->w - x)) != 0; } counts[i] += d; }
    }
  return TRUE;
}
void motion_cpu_search (GrdRdpMotionSearch *s, const uint8_t *cur, const uint8_t *last, uint32_t w, uint32_t h, GrdRdpMotionVector *v, GrdRdpMotionStats *st)
{
  static GrdRdpMotionCuda *m;
  if (m && (m->w != (int) w || m->h != (int) h)) g_clear_pointer (&m, grd_rdp_motion_cuda_free);
  if (!m) m = grd_rdp_motion_cuda_new (NULL, NULL, w, h);
  m->cur = cur; m->ref = last; g_assert (grd_rdp_motion_search_run (s, &grd_rdp_motion_cuda_backend, m, w, h, v, st));
}
