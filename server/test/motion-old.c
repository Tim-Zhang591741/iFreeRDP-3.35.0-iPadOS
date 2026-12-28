/*
 * Copyright (C) 2026 iFreeRDP contributors
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License as
 * published by the Free Software Foundation; either version 2 of the
 * License, or (at your option) any later version.
 */

#include "config.h"

#include "motion-old.h"

#include <stdlib.h>
#include <string.h>

#if defined (__SSE2__) && !defined (NO_SIMD)
#include <emmintrin.h>
#endif

#define BLOCK GRD_RDP_MOTION_BLOCK_SIZE

/* Every second row of a block is compared */
#define COMPARED_PIXELS (BLOCK * BLOCK / 2)
/* Scrolled content may be drawn slightly different */
#define MATCHED_COST (3 * COMPARED_PIXELS / 2)
/* Pixels that differ more are coded anew anyway, no matter how much they differ */
#define MAX_GROUP_SAD (8 * 8)
/* What a vector has to save. Blocks with the end of a letter matter too */
#define VECTOR_COST 32

/* Probes are the middle rows of a block */
#define PROBE_OFFSET 8
#define PROBE_HEIGHT 16
#define PROBE_PIXELS (BLOCK * PROBE_HEIGHT)
#define PROBE_MATCHED_SAD (3 * PROBE_PIXELS)
#define PROBE_MIN_DETAIL (2 * PROBE_PIXELS)

#define MAX_PROBES 40
#define MAX_PROBES_AFTER_MISSES 10
#define MAX_SIDEWAYS_PROBES 12
#define MAX_AREA_PROBES 8
#define MAX_FAILED_AREA_PROBES 4
#define AREA_X 768
#define AREA_Y 384
/* Around the motion of the last frame */
#define NEAR_AREA 32
#define N_AREA_MARKS 3
/* The same letters appear in many places, other probes have to agree */
#define MIN_AREA_SUPPORT 3

#define MAX_FOUND 16
#define MAX_NEW_VECTORS 4
#define MAX_VECTORS (1 + GRD_RDP_MOTION_N_KEPT_VECTORS + 3 * MAX_NEW_VECTORS)

/* Changes of 1 / MIN_CHANGE of the frame and less are not worth the search */
#define MIN_CHANGE 100
#define LARGE_CHANGE 10

#define GUARD_MISSES 45
#define GUARD_HITS 10
#define GUARD_HOLD_US (10 * 1000 * 1000)

typedef struct
{
  const uint8_t *current;
  const uint8_t *last;
  int width;
  int height;
} Images;

typedef struct
{
  int x;
  int y;
  /* Without motion */
  uint32_t sad;
  /* A probe with little detail almost matches many places */
  uint32_t matched_sad;
} Probe;

typedef struct
{
  GrdRdpMotionVector vector;
  uint32_t n_votes;
} FoundVector;

typedef struct
{
  FoundVector vectors[MAX_FOUND];
  uint32_t n_vectors;
} Found;

/* width is 16 or 32 */
static inline uint32_t
get_row_sad (const uint8_t *a,
             const uint8_t *b,
             int            width)
{
#if defined (__SSE2__) && !defined (NO_SIMD)
  __m128i sum;

  sum = _mm_sad_epu8 (_mm_loadu_si128 ((const __m128i *) a),
                      _mm_loadu_si128 ((const __m128i *) b));
  if (width == BLOCK)
    {
      sum = _mm_add_epi64 (sum,
                           _mm_sad_epu8 (_mm_loadu_si128 ((const __m128i *) (a + 16)),
                                         _mm_loadu_si128 ((const __m128i *) (b + 16))));
    }

  return _mm_cvtsi128_si32 (sum) + _mm_cvtsi128_si32 (_mm_srli_si128 (sum, 8));
#else
  uint32_t sum = 0;
  int i;

  for (i = 0; i < width; ++i)
    sum += abs (a[i] - b[i]);

  return sum;
#endif
}

/* Stops early, once the sum reaches the limit */
static inline uint32_t
get_sad (const Images *images,
         int           x,
         int           y,
         int           width,
         int           height,
         int           row_step,
         int           mv_x,
         int           mv_y,
         uint32_t      limit)
{
  int stride = images->width;
  const uint8_t *a = images->current + (size_t) y * stride + x;
  const uint8_t *b = images->last + (size_t) (y + mv_y) * stride + x + mv_x;
  uint32_t sad = 0;
  int i;

  for (i = 0; i < height; i += row_step)
    {
      sad += get_row_sad (a + (size_t) i * stride, b + (size_t) i * stride, width);
      if (sad >= limit)
        return sad;
    }

  return sad;
}

static inline bool
is_inside (const Images *images,
           int           x,
           int           y,
           int           width,
           int           height)
{
  return x >= 0 && y >= 0 &&
         x + width <= images->width && y + height <= images->height;
}

/*
 * Estimates what is left to code. A part of a block that moved should not lose
 * against the rest, that has just become visible. So limit every 8 pixels.
 */
static uint32_t
get_block_cost (const Images *images,
                int           x,
                int           y,
                int           width,
                int           mv_x,
                int           mv_y)
{
  int stride = images->width;
  const uint8_t *a = images->current + (size_t) y * stride + x;
  const uint8_t *b = images->last + (size_t) (y + mv_y) * stride + x + mv_x;
  int i, j;

#if defined (__SSE2__) && !defined (NO_SIMD)
  const __m128i limit = _mm_set1_epi64x (MAX_GROUP_SAD);
  __m128i sum = _mm_setzero_si128 ();

  for (i = 0; i < BLOCK; i += 2)
    {
      for (j = 0; j < width; j += 16)
        {
          __m128i sad =
            _mm_sad_epu8 (_mm_loadu_si128 ((const __m128i *) (a + (size_t) i * stride + j)),
                          _mm_loadu_si128 ((const __m128i *) (b + (size_t) i * stride + j)));

          sum = _mm_add_epi64 (sum, _mm_min_epi16 (sad, limit));
        }
    }

  return _mm_cvtsi128_si32 (sum) + _mm_cvtsi128_si32 (_mm_srli_si128 (sum, 8));
#else
  uint32_t cost = 0;

  for (i = 0; i < BLOCK; i += 2)
    {
      for (j = 0; j < width; j += 8)
        {
          uint32_t sad = 0;
          int k;

          for (k = j; k < j + 8; ++k)
            sad += abs (a[(size_t) i * stride + k] - b[(size_t) i * stride + k]);
          cost += sad < MAX_GROUP_SAD ? sad : MAX_GROUP_SAD;
        }
    }

  return cost;
#endif
}

/* Blank areas and plain lines look the same everywhere */
static uint32_t
get_detail (const Images *images,
            int           x,
            int           y)
{
  uint32_t across = 0;
  uint32_t down = 0;
  int i;

  y += PROBE_OFFSET;
  for (i = 0; i < PROBE_HEIGHT; i += 2)
    {
      const uint8_t *row = images->current + (size_t) (y + i) * images->width + x;

      across += get_row_sad (row, row + 1, BLOCK);
      /* The rows of upscaled content are equal in pairs */
      down += get_row_sad (row, row + 3 * images->width, BLOCK);
    }

  return 2 * (across < down ? across : down);
}

static bool
is_probe_match (const Images       *images,
                const Probe        *probe,
                GrdRdpMotionVector  vector)
{
  if (!is_inside (images, probe->x + vector.x, probe->y + vector.y,
                  BLOCK, PROBE_HEIGHT))
    return false;

  return get_sad (images, probe->x, probe->y, BLOCK, PROBE_HEIGHT, 1,
                  vector.x, vector.y, probe->matched_sad) < probe->matched_sad;
}

/* Takes the best place, or the closest one of several equal places */
static bool
search_line (const Images       *images,
             const Probe        *probe,
             int                 step_x,
             int                 step_y,
             int                 max_distance,
             GrdRdpMotionVector *vector)
{
  uint32_t best_sad = probe->sad / 4 < probe->matched_sad ? probe->sad / 4
                                                          : probe->matched_sad;
  bool found = false;
  int distance;
  int sign;

  for (distance = 1; distance <= max_distance; ++distance)
    {
      for (sign = -1; sign <= 1; sign += 2)
        {
          int mv_x = step_x * distance * sign;
          int mv_y = step_y * distance * sign;
          uint32_t sad;

          if (!is_inside (images, probe->x + mv_x, probe->y + mv_y,
                          BLOCK, PROBE_HEIGHT))
            continue;

          sad = get_sad (images, probe->x, probe->y, BLOCK, PROBE_HEIGHT, 1,
                         mv_x, mv_y, best_sad);
          if (sad < best_sad)
            {
              best_sad = sad;
              vector->x = mv_x;
              vector->y = mv_y;
              found = true;
            }
        }
      if (found && best_sad == 0)
        break;
    }

  return found;
}

/* The steepest places in a row of the probe */
static void
get_marks (const uint8_t *row,
           int            marks[N_AREA_MARKS])
{
  int i, j;

  for (i = 0; i < N_AREA_MARKS; ++i)
    {
      int best = -1;

      marks[i] = 0;
      for (j = 1; j < BLOCK; ++j)
        {
          int steepness = abs (row[j] - row[j - 1]);
          bool is_taken = (i > 0 && abs (j - marks[0]) < 3) ||
                          (i > 1 && abs (j - marks[1]) < 3);

          if (!is_taken && steepness > best)
            {
              best = steepness;
              marks[i] = j;
            }
        }
    }
}

static bool
has_support (const Images       *images,
             const Probe        *probes,
             uint32_t            n_probes,
             GrdRdpMotionVector  vector)
{
  uint32_t n_needed = n_probes < MIN_AREA_SUPPORT ? n_probes : MIN_AREA_SUPPORT;
  uint32_t i;

  for (i = 0; i < n_probes && n_needed > 0; ++i)
    {
      if (is_probe_match (images, &probes[i], vector))
        --n_needed;
    }

  return n_needed == 0;
}

/* Finds the places where the marks have the same brightness, for 16 columns */
static inline uint32_t
compare_marks (const uint8_t *row,
               const uint8_t *last_row,
               const int      marks[N_AREA_MARKS])
{
#if defined (__SSE2__) && !defined (NO_SIMD)
  __m128i equal = _mm_set1_epi8 (-1);
  int i;

  for (i = 0; i < N_AREA_MARKS; ++i)
    {
      __m128i pixels = _mm_loadu_si128 ((const __m128i *) (last_row + marks[i]));

      equal = _mm_and_si128 (equal,
                             _mm_cmpeq_epi8 (pixels,
                                             _mm_set1_epi8 (row[marks[i]])));
    }

  return _mm_movemask_epi8 (equal);
#else
  uint32_t mask = 0;
  int i;

  for (i = 0; i < 16; ++i)
    {
      if (last_row[i + marks[0]] == row[marks[0]] &&
          last_row[i + marks[1]] == row[marks[1]] &&
          last_row[i + marks[2]] == row[marks[2]])
        mask |= 1u << i;
    }

  return mask;
#endif
}

/*
 * Looks in all directions around a place, for content that is unchanged apart
 * from its place, like a window that is dragged.
 */
static bool
search_area (const Images       *images,
             const Probe        *probe,
             const Probe        *probes,
             uint32_t            n_probes,
             GrdRdpMotionVector  center,
             int                 distance_x,
             int                 distance_y,
             GrdRdpMotionVector *vector)
{
  const int stride = images->width;
  const uint8_t *row_1 = images->current +
                         (size_t) (probe->y + PROBE_HEIGHT / 4) * stride + probe->x;
  const uint8_t *row_2 = row_1 + PROBE_HEIGHT / 2 * stride;
  int marks_1[N_AREA_MARKS];
  int marks_2[N_AREA_MARKS];
  int min_x = probe->x + center.x - distance_x;
  int max_x = probe->x + center.x + distance_x;
  int i;

  if (min_x < 0)
    min_x = 0;
  if (max_x > images->width - BLOCK)
    max_x = images->width - BLOCK;

  get_marks (row_1, marks_1);
  get_marks (row_2, marks_2);

  /* The closest rows first */
  for (i = 0; i <= 2 * distance_y; ++i)
    {
      int y = probe->y + center.y + (i % 2 ? -(i + 1) / 2 : i / 2);
      const uint8_t *last_row_1;
      int x;

      if (y < 0 || y + PROBE_HEIGHT > images->height)
        continue;

      last_row_1 = images->last + (size_t) (y + PROBE_HEIGHT / 4) * stride;

      /* The remainder of less than 16 pixels at the end is left out */
      for (x = min_x; x + 15 <= max_x; x += 16)
        {
          uint32_t mask = compare_marks (row_1, last_row_1 + x, marks_1);

          if (!mask)
            continue;

          mask &= compare_marks (row_2,
                                 last_row_1 + PROBE_HEIGHT / 2 * stride + x,
                                 marks_2);
          for (; mask; mask &= mask - 1)
            {
              GrdRdpMotionVector candidate;

              candidate.x = x + __builtin_ctz (mask) - probe->x;
              candidate.y = y - probe->y;
              if (is_probe_match (images, probe, candidate) &&
                  has_support (images, probes, n_probes, candidate))
                {
                  *vector = candidate;
                  return true;
                }
            }
        }
    }

  return false;
}

static void
add_vote (Found              *found,
          GrdRdpMotionVector  vector)
{
  uint32_t i;

  for (i = 0; i < found->n_vectors; ++i)
    {
      if (found->vectors[i].vector.x == vector.x &&
          found->vectors[i].vector.y == vector.y)
        {
          ++found->vectors[i].n_votes;
          return;
        }
    }

  if (found->n_vectors < MAX_FOUND)
    {
      found->vectors[found->n_vectors].vector = vector;
      found->vectors[found->n_vectors++].n_votes = 1;
    }
}

static void
add_vector (GrdRdpMotionVector *vectors,
            uint32_t           *n_vectors,
            GrdRdpMotionVector  vector)
{
  uint32_t i;

  for (i = 0; i < *n_vectors; ++i)
    {
      if (vectors[i].x == vector.x && vectors[i].y == vector.y)
        return;
    }

  vectors[(*n_vectors)++] = vector;
}

/* Moves the vectors with the most votes to the list */
static void
take_found_vectors (Found              *found,
                    GrdRdpMotionVector *vectors,
                    uint32_t           *n_vectors)
{
  uint32_t i, j;

  for (i = 0; i < MAX_NEW_VECTORS; ++i)
    {
      FoundVector *best = NULL;

      for (j = 0; j < found->n_vectors; ++j)
        {
          if (found->vectors[j].n_votes > 0 &&
              (!best || found->vectors[j].n_votes > best->n_votes))
            best = &found->vectors[j];
        }
      if (!best)
        break;

      add_vector (vectors, n_vectors, best->vector);
      best->n_votes = 0;
    }

  found->n_vectors = 0;
}

static uint32_t
drop_explained_probes (const Images             *images,
                       Probe                    *probes,
                       uint32_t                  n_probes,
                       const GrdRdpMotionVector *vectors,
                       uint32_t                  n_vectors)
{
  uint32_t n_left = 0;
  uint32_t i, j;

  for (i = 0; i < n_probes; ++i)
    {
      for (j = 1; j < n_vectors; ++j)
        {
          if (is_probe_match (images, &probes[i], vectors[j]))
            break;
        }
      if (j == n_vectors)
        probes[n_left++] = probes[i];
    }

  return n_left;
}

/* Whether one of the vectors, that are already known, applies to the probe too */
static bool
vote_for_known_vector (const Images             *images,
                       const Probe              *probe,
                       const GrdRdpMotionVector *vectors,
                       uint32_t                  n_vectors,
                       Found                    *found)
{
  uint32_t i;

  for (i = 0; i < found->n_vectors; ++i)
    {
      if (is_probe_match (images, probe, found->vectors[i].vector))
        {
          ++found->vectors[i].n_votes;
          return true;
        }
    }

  for (i = 1; i < n_vectors; ++i)
    {
      if (is_probe_match (images, probe, vectors[i]))
        return true;
    }

  return false;
}

/*
 * Content usually moves up or down, sometimes sideways, and rarely in both
 * directions. The first vector is no motion.
 */
static uint32_t
find_vectors (GrdRdpMotionSearch *search,
              const Images       *images,
              Probe              *probes,
              uint32_t            n_probes,
              GrdRdpMotionVector *vectors)
{
  uint32_t n_all_probes = n_probes;
  GrdRdpMotionVector vector;
  Found found = {0};
  uint32_t n_vectors = 1;
  uint32_t n_tries;
  uint32_t n_failed = 0;
  uint32_t i;

  vectors[0] = (GrdRdpMotionVector) {0};

  for (i = 0; i < search->n_last_vectors; ++i)
    add_vector (vectors, &n_vectors, search->last_vectors[i]);

  for (i = 0; i < n_probes; ++i)
    {
      if (!vote_for_known_vector (images, &probes[i], vectors, n_vectors, &found) &&
          search_line (images, &probes[i], 0, 1, GRD_RDP_MOTION_MAX_Y, &vector))
        add_vote (&found, vector);
    }
  take_found_vectors (&found, vectors, &n_vectors);

  n_probes = drop_explained_probes (images, probes, n_probes, vectors, n_vectors);
  if (n_probes * 4 < n_all_probes)
    return n_vectors;

  n_tries = n_probes < MAX_SIDEWAYS_PROBES ? n_probes : MAX_SIDEWAYS_PROBES;
  for (i = 0; i < n_tries; ++i)
    {
      const Probe *probe = &probes[i * n_probes / n_tries];

      if (!vote_for_known_vector (images, probe, vectors, n_vectors, &found) &&
          search_line (images, probe, 1, 0, GRD_RDP_MOTION_MAX_X, &vector))
        add_vote (&found, vector);
    }
  take_found_vectors (&found, vectors, &n_vectors);

  n_probes = drop_explained_probes (images, probes, n_probes, vectors, n_vectors);
  if (n_probes * 4 < n_all_probes * 3)
    return n_vectors;

  n_tries = n_probes < MAX_AREA_PROBES ? n_probes : MAX_AREA_PROBES;
  for (i = 0; i < n_tries && n_failed < MAX_FAILED_AREA_PROBES; ++i)
    {
      /* Begin in the middle. What a window uncovers is at the edges */
      const Probe *probe = &probes[(i + n_tries / 2) % n_tries * n_probes / n_tries];
      bool is_found = false;
      uint32_t j;

      if (vote_for_known_vector (images, probe, vectors, n_vectors, &found))
        continue;

      for (j = 0; j < search->n_last_vectors && !is_found; ++j)
        {
          is_found = search_area (images, probe, probes, n_probes,
                                  search->last_vectors[j],
                                  NEAR_AREA, NEAR_AREA, &vector);
        }

      /* This takes the longest. If it does not help, do not repeat it often */
      if (!is_found && search->n_misses % 4 == 0)
        {
          is_found = search_area (images, probe, probes, n_probes, vectors[0],
                                  AREA_X, AREA_Y, &vector);
        }

      if (is_found)
        add_vote (&found, vector);
      else
        ++n_failed;
    }
  take_found_vectors (&found, vectors, &n_vectors);

  return n_vectors;
}

/* Takes the block with the most detail out of every part of the change */
static uint32_t
place_probes (const Images       *images,
              const uint8_t      *is_changed,
              uint32_t            n_blocks,
              uint32_t            n_changed,
              uint32_t            max_probes,
              Probe              *probes)
{
  int cols = (images->width + BLOCK - 1) / BLOCK;
  uint32_t n_probes = 0;
  uint32_t n_seen = 0;
  uint32_t part = 0;
  uint32_t best_detail = 0;
  Probe best = {0};
  uint32_t i;

  for (i = 0; i < n_blocks; ++i)
    {
      int x = i % cols * BLOCK;
      int y = i / cols * BLOCK;
      uint32_t detail;

      if (!is_changed[i])
        continue;

      if ((uint64_t) n_seen * max_probes / n_changed != part)
        {
          if (best_detail >= PROBE_MIN_DETAIL)
            probes[n_probes++] = best;
          part = (uint64_t) n_seen * max_probes / n_changed;
          best_detail = 0;
        }
      ++n_seen;

      if (x + BLOCK > images->width)
        continue;

      detail = get_detail (images, x, y);
      if (detail > best_detail)
        {
          best_detail = detail;
          best.x = x;
          best.y = y + PROBE_OFFSET;
          best.matched_sad = detail / 3 < PROBE_MATCHED_SAD ? detail / 3
                                                            : PROBE_MATCHED_SAD;
        }
    }
  if (best_detail >= PROBE_MIN_DETAIL)
    probes[n_probes++] = best;

  for (i = 0; i < n_probes; ++i)
    {
      probes[i].sad = get_sad (images, probes[i].x, probes[i].y,
                               BLOCK, PROBE_HEIGHT, 1, 0, 0, UINT32_MAX);
    }

  return n_probes;
}

static void
choose_vectors (GrdRdpMotionSearch       *search,
                const Images             *images,
                const uint8_t            *is_changed,
                const GrdRdpMotionVector *candidates,
                uint32_t                  n_candidates,
                GrdRdpMotionVector       *vectors,
                GrdRdpMotionStats        *stats)
{
  int cols = (images->width + BLOCK - 1) / BLOCK;
  uint32_t n_uses[MAX_VECTORS] = {0};
  uint32_t i, j;

  for (i = 0; i < stats->total_blocks; ++i)
    {
      int x = i % cols * BLOCK;
      int y = i / cols * BLOCK;
      int width = images->width - x < BLOCK ? images->width - x : BLOCK;
      uint32_t scale = BLOCK / width;
      uint32_t best_cost;
      uint32_t best = 0;

      if (!is_changed[i])
        continue;

      best_cost = scale * get_block_cost (images, x, y, width, 0, 0);
      for (j = 1; j < n_candidates; ++j)
        {
          uint32_t vector_cost = best ? 0 : VECTOR_COST;
          uint32_t cost;

          if (best_cost <= vector_cost)
            break;
          if (!is_inside (images, x + candidates[j].x, y + candidates[j].y,
                          width, BLOCK))
            continue;

          cost = scale * get_block_cost (images, x, y, width,
                                         candidates[j].x, candidates[j].y);
          if (cost + vector_cost < best_cost)
            {
              best_cost = cost;
              best = j;
            }
        }

      if (best_cost <= MATCHED_COST)
        {
          ++stats->matched_blocks;
          ++n_uses[best];
        }
      vectors[i] = candidates[best];
    }

  /* The next frame often moves the same way */
  search->n_last_vectors = 0;
  for (i = 0; i < GRD_RDP_MOTION_N_KEPT_VECTORS; ++i)
    {
      uint32_t best = 0;

      for (j = 1; j < n_candidates; ++j)
        {
          if (n_uses[j] > (best ? n_uses[best] : 0))
            best = j;
        }
      if (!best)
        break;

      if (i == 0 && n_uses[best] >= n_uses[0])
        stats->main_vector = candidates[best];
      search->last_vectors[search->n_last_vectors++] = candidates[best];
      n_uses[best] = 0;
    }
}

static bool
is_large (const GrdRdpMotionStats *stats)
{
  return stats->changed_blocks * LARGE_CHANGE >= stats->total_blocks &&
         stats->changed_blocks > 0;
}

static bool
is_usable (const GrdRdpMotionStats *stats)
{
  return stats->matched_blocks * 2 >= stats->changed_blocks;
}

void
old_grd_rdp_motion_search_run (GrdRdpMotionSearch *search,
                           const uint8_t      *current,
                           const uint8_t      *last,
                           uint32_t            width,
                           uint32_t            height,
                           GrdRdpMotionVector *vectors,
                           GrdRdpMotionStats  *stats)
{
  Images images = { current, last, width, height };
  int cols = (width + BLOCK - 1) / BLOCK;
  uint32_t n_blocks = cols * (height / BLOCK);
  GrdRdpMotionVector candidates[MAX_VECTORS];
  Probe probes[MAX_PROBES];
  uint8_t *is_changed;
  uint32_t n_probes;
  uint32_t n_candidates;
  uint32_t i;

  *stats = (GrdRdpMotionStats) {0};
  stats->total_blocks = n_blocks;
  memset (vectors, 0, n_blocks * sizeof (GrdRdpMotionVector));

  is_changed = calloc (n_blocks, 1);
  if (!is_changed)
    return;

  for (i = 0; i < n_blocks; ++i)
    {
      int x = i % cols * BLOCK;
      int block_width = (int) width - x < BLOCK ? (int) width - x : BLOCK;

      if (get_sad (&images, x, i / cols * BLOCK, block_width, BLOCK, 2,
                   0, 0, 1) > 0)
        {
          is_changed[i] = 1;
          ++stats->changed_blocks;
        }
    }

  if (stats->changed_blocks * MIN_CHANGE < n_blocks)
    {
      stats->changed_blocks = 0;
      search->n_last_vectors = 0;
      free (is_changed);
      return;
    }

  n_probes = place_probes (&images, is_changed, n_blocks, stats->changed_blocks,
                           search->n_misses ? MAX_PROBES_AFTER_MISSES : MAX_PROBES,
                           probes);
  n_candidates = find_vectors (search, &images, probes, n_probes, candidates);
  choose_vectors (search, &images, is_changed, candidates, n_candidates,
                  vectors, stats);

  if (is_usable (stats))
    search->n_misses = 0;
  else if (is_large (stats))
    ++search->n_misses;

  free (is_changed);
}

void
old_grd_rdp_motion_guard_update (GrdRdpMotionGuard       *guard,
                             const GrdRdpMotionStats *stats,
                             int64_t                  now_us)
{
  if (!is_large (stats))
    return;

  if (is_usable (stats))
    {
      ++guard->n_hits;
      guard->n_misses = 0;
    }
  else
    {
      ++guard->n_misses;
      guard->n_hits = 0;
    }

  if (guard->changed_us && now_us - guard->changed_us < GUARD_HOLD_US)
    return;

  if (guard->avoid_hints ? guard->n_hits >= GUARD_HITS
                         : guard->n_misses >= GUARD_MISSES)
    {
      guard->avoid_hints = !guard->avoid_hints;
      guard->changed_us = now_us;
    }
}
