#include "quant.h"

#include <math.h>
#include <string.h>

const uint8_t q_cycle_sets[4][3] = { { 214, 4, 0 }, { 218, 4, 0 }, { 231, 5, 1 }, { 238, 4, 0 } };

static int is_cycle(int i)
{
    int s;
    for (s = 0; s < 4; s++)
        if (i >= q_cycle_sets[s][0] && i < q_cycle_sets[s][0] + q_cycle_sets[s][1])
            return 1;
    return 0;
}

/* Luma-weighted squared RGB distance: cheap and good enough for picking from 236 colours. */
static double dist2(const double *a, const double *b)
{
    double dr = a[0] - b[0], dg = a[1] - b[1], db = a[2] - b[2];
    return dr * dr * 0.30 + dg * dg * 0.59 + db * db * 0.11;
}

void quant_build(const uint8_t *pal6, const uint32_t hist[256], const uint8_t *dark, int reserve, Quant *q)
{
    enum { KMAX = Q_BASE - Q_FIRST_FREE };
    const int K = KMAX - reserve, nbase = Q_BASE - reserve;
    double rgb[256][3], cent[KMAX][3], acc[KMAX][4], wsum = 0, esum = 0;
    int member[256], order[256], nfree = 0, i, j, it, s, slot;

    memset(q, 0, sizeof(*q));
    for (i = 0; i < 256; i++)
        for (j = 0; j < 3; j++)
            rgb[i][j] = pal6[i * 3 + j] * 255.0 / 63.0;

    /* Free colours, sorted by usage, most used first; they seed the clusters. */
    for (i = 0; i < 256; i++)
        if (!is_cycle(i) && hist[i])
            order[nfree++] = i;
    for (i = 1; i < nfree; i++) {
        int v = order[i];
        for (j = i; j > 0 && hist[order[j - 1]] < hist[v]; j--)
            order[j] = order[j - 1];
        order[j] = v;
    }
    for (j = 0; j < K; j++)
        memcpy(cent[j], rgb[order[j < nfree ? j : nfree - 1]], sizeof(cent[j]));

    for (it = 0; it < 40; it++) {
        memset(acc, 0, sizeof(acc));
        for (i = 0; i < nfree; i++) {
            int c = order[i], best = 0;
            double bd = 1e30;
            for (j = 0; j < K; j++) {
                double d = dist2(rgb[c], cent[j]);
                if (d < bd) {
                    bd = d;
                    best = j;
                }
            }
            member[c] = best;
            for (s = 0; s < 3; s++)
                acc[best][s] += rgb[c][s] * hist[c];
            acc[best][3] += hist[c];
        }
        for (j = 0; j < K; j++)
            if (acc[j][3] > 0)
                for (s = 0; s < 3; s++)
                    cent[j][s] = acc[j][s] / acc[j][3];
    }

    /* Base colours. */
    for (j = 0; j < K; j++)
        for (s = 0; s < 3; s++)
            q->rgb[Q_FIRST_FREE + j][s] = (uint8_t)(cent[j][s] + 0.5);
    slot = Q_FIRST_CYCLE;
    for (s = 0; s < 4; s++)
        for (i = q_cycle_sets[s][0]; i < q_cycle_sets[s][0] + q_cycle_sets[s][1]; i++, slot++) {
            q->map[i] = (uint8_t)slot;
            for (j = 0; j < 3; j++)
                q->rgb[slot][j] = (uint8_t)(rgb[i][j] + 0.5);
        }

    /* Map every original index, used or not, to its nearest new base colour. */
    for (i = 0; i < 256; i++) {
        double bd = 1e30, d;
        int best = 0;
        if (is_cycle(i))
            continue;
        if (hist[i] && !is_cycle(i)) {
            best = Q_FIRST_FREE + member[i];
        } else {
            for (j = 0; j < nbase; j++) {
                double c[3] = { q->rgb[j][0], q->rgb[j][1], q->rgb[j][2] };
                d = dist2(rgb[i], c);
                if (d < bd) {
                    bd = d;
                    best = j;
                }
            }
        }
        q->map[i] = (uint8_t)best;
    }
    q->map[0] = 0; /* monochrome sprites draw colour 0: keep it pure black */

    /* Error statistics over the art actually used. */
    for (i = 0; i < 256; i++) {
        double c[3], e;
        int n = q->map[i];
        if (!hist[i])
            continue;
        c[0] = q->rgb[n][0];
        c[1] = q->rgb[n][1];
        c[2] = q->rgb[n][2];
        e = sqrt(dist2(rgb[i], c));
        esum += e * hist[i];
        wsum += hist[i];
        if (e > q->max_err)
            q->max_err = e;
    }
    q->mean_err = wsum > 0 ? esum / wsum : 0;

    /* Shadow half: the original darkening of each base colour's members, averaged.
     * Reserved entries (and their shadows) stay black for the caller to fill. */
    for (j = 0; j < nbase; j++) {
        double a[4] = { 0, 0, 0, 0 };
        for (i = 0; i < 256; i++) {
            double w;
            int d;
            if (q->map[i] != j)
                continue;
            w = hist[i] ? hist[i] : 1e-3;
            d = dark ? dark[i] : -1;
            for (s = 0; s < 3; s++)
                a[s] += (d >= 0 ? rgb[d][s] : rgb[i][s] * 0.5) * w;
            a[3] += w;
        }
        for (s = 0; s < 3; s++)
            q->rgb[Q_BASE + j][s] = (uint8_t)(a[3] > 0 ? a[s] / a[3] + 0.5 : (uint8_t)(q->rgb[j][s] >> 1));
    }
}

int quant_is_cycle(int i) { return is_cycle(i); }

void quant_identity(const uint8_t *pal6, Quant *q)
{
    int i, c;
    memset(q, 0, sizeof *q);
    for (i = 0; i < 256; i++) {
        for (c = 0; c < 3; c++)
            q->rgb[i][c] = (uint8_t)(pal6[i * 3 + c] * 255 / 63);
        q->map[i] = (uint8_t)i;
    }
}
