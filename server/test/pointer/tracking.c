/* iPad 指针换算：gcc -fsanitize=undefined -I<Misc> tracking.c PointerTracking.c -lm */
#include "PointerTracking.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#define L 2751.0
static double rnd(double m) { return m * rand() / RAND_MAX; }
int main(void)
{
	double worst = 0; int unreached = 0, far = 0;
	for (int i = 0; i < 200000; i++)
	{
		const double p0 = rnd(L), c0 = rnd(L); double p = p0, c = c0;
		assert(fabs(c0 - p0) < 2 || pointer_tracking_move(c, p, p, 0, L) == c); /* 不动就不跳 */
		/* 任意走动：方向不反、每步不超过 2 倍、不出界 */
		for (int k = 0; k < 20; k++)
		{
			const double q = fmin(fmax(p + rnd(80) - 40, 0), L), n = pointer_tracking_move(c, p, q, 0, L);
			assert(n >= 0 && n <= L);
			if (fabs(c - p) >= 2) { assert((n - c) * (q - p) >= 0); assert(fabs(n - c) <= 2 * fabs(q - p) + 1e-9); }
			else assert(n == q);
			p = q; c = n;
		}
		/* 来回推到两边：几次之后两端都能到，并且重合 */
		int trips = 0;
		for (; trips < 6 && fabs(c - p) >= 2; trips++)
			for (int s = 0; s < 40; s++) { const double q = trips % 2 ? L * (s + 1) / 40 : p * (39 - s) / (40 - s); c = pointer_tracking_move(c, p, q, 0, L); p = q; }
		if (fabs(c - p) >= 2) unreached++;
		if (trips > worst) worst = trips;
		/* 一次直接推到右边 */
		p = p0; c = c0; if (p < L - 1) { c = pointer_tracking_move(c, p, L, 0, L); if (c < L - 2) far++; }
	}
	printf("%s 指针换算：最多单程 %.0f 次后重合，未重合 %d；一次推到右边仍够不到边的占 %.1f%%\n", unreached ? "FAIL" : "PASS", worst, unreached, far / 2000.0);
	return unreached != 0;
}
