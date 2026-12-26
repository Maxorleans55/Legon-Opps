/* Legon Ops - a small 3D fire and smoke simulation that writes the game's animated effect textures.
 *
 *   gcc -O3 -march=native -ffast-math -fopenmp fire_sim.c -lm -o fire_sim
 *   ./fire_sim explosion out.raw      (64 frames)      ./fire_sim puff out.raw
 *
 * Stable-fluids solver (semi-Lagrangian advection with MacCormack correction for smoke, buoyancy, vorticity
 * confinement, pressure projection) on an N^3 grid, then each frame is ray-marched from the side: how lit the
 * smoke is (R), how hot the fire is (G) and how much it covers (A). Output: 64 frames of 256x256 RGBA bytes.
 */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define N 112
#define N3 (N * N * N)
#define IX(x, y, z) ((x) + N * ((y) + N * (z)))   /* y is up */
#define PX 256
typedef float f32;
static f32 *u, *v, *w, *d, *t, *a, *b, *c, *p, *dv, *wx, *wy, *wz, *wm;

static f32 *grid(void) { return calloc(N3, sizeof(f32)); }
static f32 clampf(f32 x, f32 lo, f32 hi) { return x < lo ? lo : x > hi ? hi : x; }

static f32 samp(const f32 *q, f32 x, f32 y, f32 z) {
    x = clampf(x, 0, N - 1.001f); y = clampf(y, 0, N - 1.001f); z = clampf(z, 0, N - 1.001f);
    int i = (int)x, j = (int)y, k = (int)z;
    f32 fx = x - i, fy = y - j, fz = z - k;
    const f32 *o = q + IX(i, j, k);
#define L(m, n, s) ((m) + ((n) - (m)) * (s))
    f32 e = L(L(o[0], o[1], fx), L(o[N], o[N + 1], fx), fy);
    o += N * N;
    return L(e, L(L(o[0], o[1], fx), L(o[N], o[N + 1], fx), fy), fz);
}

static void advect(f32 *out, const f32 *q, f32 dt, int sharp) {
#pragma omp parallel for
    for (int k = 0; k < N; k++) for (int j = 0; j < N; j++) for (int i = 0; i < N; i++) {
        int n = IX(i, j, k);
        out[n] = samp(q, i - dt * u[n], j - dt * v[n], k - dt * w[n]);
    }
    if (!sharp) return;
    static f32 *back = 0;
    if (!back) back = grid();
#pragma omp parallel for
    for (int k = 0; k < N; k++) for (int j = 0; j < N; j++) for (int i = 0; i < N; i++) {
        int n = IX(i, j, k);
        back[n] = samp(out, i + dt * u[n], j + dt * v[n], k + dt * w[n]);
    }
#pragma omp parallel for
    for (int k = 1; k < N - 1; k++) for (int j = 1; j < N - 1; j++) for (int i = 1; i < N - 1; i++) {
        int n = IX(i, j, k);
        f32 e = out[n] + 0.5f * (q[n] - back[n]);
        f32 x = clampf(i - dt * u[n], 0, N - 1.001f), y = clampf(j - dt * v[n], 0, N - 1.001f), z = clampf(k - dt * w[n], 0, N - 1.001f);
        const f32 *o = q + IX((int)x, (int)y, (int)z);
        f32 lo = 1e9f, hi = -1e9f;
        for (int s = 0; s < 8; s++) { f32 g = o[(s & 1) + ((s >> 1) & 1) * N + (s >> 2) * N * N]; if (g < lo) lo = g; if (g > hi) hi = g; }
        back[n] = clampf(e, lo, hi);
    }
#pragma omp parallel for
    for (int k = 1; k < N - 1; k++) memcpy(out + IX(0, 0, k), back + IX(0, 0, k), N * N * sizeof(f32));
}

static void project(int iters) {
#pragma omp parallel for
    for (int k = 1; k < N - 1; k++) for (int j = 1; j < N - 1; j++) for (int i = 1; i < N - 1; i++) {
        int n = IX(i, j, k);
        dv[n] = -0.5f * (u[n + 1] - u[n - 1] + v[n + N] - v[n - N] + w[n + N * N] - w[n - N * N]) + a[n];   /* a: expansion */
    }
    memset(p, 0, N3 * sizeof(f32));
    for (int s = 0; s < iters * 2; s++)
#pragma omp parallel for
        for (int k = 1; k < N - 1; k++) for (int j = 1; j < N - 1; j++) for (int i = 1 + ((j + k + s) & 1); i < N - 1; i += 2) {
            int n = IX(i, j, k);
            f32 dn = j == 1 ? p[n] : p[n - N];                 /* the ground is solid, the rest is open */
            f32 q = (dv[n] + p[n + 1] + p[n - 1] + p[n + N] + dn + p[n + N * N] + p[n - N * N]) / 6.f;
            p[n] += 1.8f * (q - p[n]);
        }
#pragma omp parallel for
    for (int k = 1; k < N - 1; k++) for (int j = 1; j < N - 1; j++) for (int i = 1; i < N - 1; i++) {
        int n = IX(i, j, k);
        u[n] -= 0.5f * (p[n + 1] - p[n - 1]);
        v[n] -= 0.5f * (p[n + N] - (j == 1 ? p[n] : p[n - N]));
        w[n] -= 0.5f * (p[n + N * N] - p[n - N * N]);
        if (j == 1 && v[n] < 0) v[n] = 0;
    }
}

static void swirl(f32 eps, f32 dt) {
#pragma omp parallel for
    for (int k = 1; k < N - 1; k++) for (int j = 1; j < N - 1; j++) for (int i = 1; i < N - 1; i++) {
        int n = IX(i, j, k);
        wx[n] = 0.5f * (w[n + N] - w[n - N] - v[n + N * N] + v[n - N * N]);
        wy[n] = 0.5f * (u[n + N * N] - u[n - N * N] - w[n + 1] + w[n - 1]);
        wz[n] = 0.5f * (v[n + 1] - v[n - 1] - u[n + N] + u[n - N]);
        wm[n] = sqrtf(wx[n] * wx[n] + wy[n] * wy[n] + wz[n] * wz[n]);
    }
#pragma omp parallel for
    for (int k = 2; k < N - 2; k++) for (int j = 2; j < N - 2; j++) for (int i = 2; i < N - 2; i++) {
        int n = IX(i, j, k);
        f32 gx = wm[n + 1] - wm[n - 1], gy = wm[n + N] - wm[n - N], gz = wm[n + N * N] - wm[n - N * N];
        f32 l = 1.f / (sqrtf(gx * gx + gy * gy + gz * gz) + 1e-4f);
        gx *= l; gy *= l; gz *= l;
        u[n] += dt * eps * (gy * wz[n] - gz * wy[n]);
        v[n] += dt * eps * (gz * wx[n] - gx * wz[n]);
        w[n] += dt * eps * (gx * wy[n] - gy * wx[n]);
    }
}

static f32 hash(int x, int y, int z) {
    unsigned h = (unsigned)x * 374761393u + (unsigned)y * 668265263u + (unsigned)z * 2147483647u + 77u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return ((h ^ (h >> 16)) & 0xffff) / 65535.f;
}
static f32 noise(f32 x, f32 y, f32 z) {
    int i = (int)floorf(x), j = (int)floorf(y), k = (int)floorf(z);
    f32 fx = x - i, fy = y - j, fz = z - k;
    fx = fx * fx * (3 - 2 * fx); fy = fy * fy * (3 - 2 * fy); fz = fz * fz * (3 - 2 * fz);
#define H(m, n, s) hash(i + (m), j + (n), k + (s))
    return L(L(L(H(0, 0, 0), H(1, 0, 0), fx), L(H(0, 1, 0), H(1, 1, 0), fx), fy), L(L(H(0, 0, 1), H(1, 0, 1), fx), L(H(0, 1, 1), H(1, 1, 1), fx), fy), fz);
}
static f32 fbm(f32 x, f32 y, f32 z) { return 0.5f * noise(x, y, z) + 0.28f * noise(x * 2.1f, y * 2.1f, z * 2.1f) + 0.16f * noise(x * 4.3f, y * 4.3f, z * 4.3f) + 0.06f * noise(x * 9, y * 9, z * 9); }

static void render(FILE *f, f32 fade, int boom) {
    static f32 *lit = 0;
    if (!lit) lit = grid();
    const f32 ext = boom ? 0.115f : 0.075f;
    /* light comes from above and a little to the left: march it down layer by layer */
#pragma omp parallel for
    for (int k = 0; k < N; k++) for (int i = 0; i < N; i++) lit[IX(i, N - 1, k)] = 1.f;
    for (int j = N - 2; j >= 0; j--)
#pragma omp parallel for
        for (int k = 0; k < N; k++) for (int i = 0; i < N; i++) {
            f32 up = samp(lit, i - 0.55f, j + 1, k + 0.35f);
            lit[IX(i, j, k)] = up * expf(-ext * 1.1f * d[IX(i, j + 1, k)]);
        }
    static unsigned char img[PX * PX * 4];
#pragma omp parallel for
    for (int y = 0; y < PX; y++) for (int x = 0; x < PX; x++) {
        f32 sx = (x + 0.5f) / PX * N, sy = (1.f - (y + 0.5f) / PX) * N;
        f32 tr = 1, li = 0, hot = 0;
        for (int k = 1; k < N - 1; k++) {
            f32 de = samp(d, sx, sy, k);
            f32 te = samp(t, sx, sy, k);
            if (de < 0.004f && te < 0.02f) continue;
            f32 al = 1.f - expf(-ext * de);
            li += tr * al * (0.16f + 0.84f * samp(lit, sx, sy, k));
            f32 h = clampf(te - 0.16f, 0, 4);
            hot += tr * h * h * 0.075f;
            tr *= 1.f - al;
            if (tr < 0.01f) break;
        }
        f32 cov = 1 - tr;
        /* keep the frame's border empty so frames never bleed into each other */
        f32 ex = fabsf((x + 0.5f) / PX * 2 - 1), ey = fabsf((y + 0.5f) / PX * 2 - 1), e = ex > ey ? ex : ey;
        f32 m = clampf((0.97f - e) / 0.12f, 0, 1) * fade;
        unsigned char *q = img + 4 * (y * PX + x);
        q[0] = (unsigned char)(255 * clampf(cov > 1e-3f ? li / cov : 0.5f, 0, 1));
        q[1] = (unsigned char)(255 * clampf(sqrtf(1 - expf(-hot)) * m, 0, 1));
        q[2] = 0;
        q[3] = (unsigned char)(255 * clampf(cov * m, 0, 1));
    }
    fwrite(img, 1, sizeof img, f);
}

int main(int argc, char **argv) {
    const int boom = argc > 1 && !strcmp(argv[1], "explosion");
    FILE *f = fopen(argc > 2 ? argv[2] : "out.raw", "wb");
    f32 **all[] = { &u, &v, &w, &d, &t, &a, &b, &c, &p, &dv, &wx, &wy, &wz, &wm };
    for (int i = 0; i < 14; i++) *all[i] = grid();
    const f32 cx = N / 2.f, cz = N / 2.f, cy = boom ? N * 0.15f : N * 0.42f, r0 = boom ? N * 0.105f : N * 0.12f;
    for (int k = 0; k < N; k++) for (int j = 1; j < N; j++) for (int i = 0; i < N; i++) {
        int n = IX(i, j, k);
        f32 x = (i - cx) / r0, y = (j - cy) / r0, z = (k - cz) / r0, r = sqrtf(x * x + y * y + z * z);
        f32 lump = fbm(i * 0.085f + 3, j * 0.085f, k * 0.085f + 9);
        f32 s = clampf((1.25f + (lump - 0.5f) * 1.9f - r) * 4, 0, 1);
        d[n] = s * (boom ? 2.4f : 1.6f);
        t[n] = boom ? s * (2.2f + 2.f * (lump - 0.4f)) : 0;
        f32 kick = s * (boom ? 1.9f : 1.15f) * (0.35f + 1.6f * lump) / (r + 0.35f);
        u[n] = x * kick; v[n] = (y + (boom ? 0.7f : 0.1f)) * kick; w[n] = z * kick;
    }
    const int sub = 2;
    for (int fr = 0; fr < 64; fr++) {
        f32 fade = clampf((63 - fr) / 20.f, 0, 1);
        render(f, fade * fade * (3 - 2 * fade), boom);
        for (int s = 0; s < sub; s++) {
            const f32 dt = 0.62f, age = fr + s / (f32)sub;
            const f32 blow = boom ? 0.74f * expf(-age / 2.7f) : 0.26f * expf(-age / 3.0f);
#pragma omp parallel for
            for (int n = 0; n < N3; n++) {
                f32 h = boom ? clampf(t[n], 0, 2) : d[n] * 0.5f;
                a[n] = blow * clampf(h, 0, 1);                                    /* hot gas expands */
                v[n] += dt * (boom ? 0.050f * clampf(t[n], 0, 2.5f) + 0.0020f * d[n] : 0.006f * d[n]);
                f32 dr = boom ? 0.984f : 0.962f;
                u[n] *= dr; v[n] *= boom ? 0.980f : dr; w[n] *= dr;
            }
            swirl(boom ? 0.34f : 0.26f, dt);
            project(26);
            advect(b, u, dt, 0); advect(c, v, dt, 0); advect(dv, w, dt, 0);
            f32 *q = u; u = b; b = q; q = v; v = c; c = q; q = w; w = dv; dv = q;
            advect(b, d, dt, 1); q = d; d = b; b = q;
            advect(b, t, dt, 1); q = t; t = b; b = q;
#pragma omp parallel for
            for (int n = 0; n < N3; n++) {
                f32 T = t[n];
                d[n] = d[n] * (boom ? 0.9985f : 0.990f) + (boom && T > 0.1f && T < 0.9f ? 0.030f * dt : 0);   /* cooling fire makes soot */
                t[n] = clampf(T - dt * (0.012f + 0.034f * T * T / (1 + T)), 0, 9);
            }
        }
    }
    fclose(f);
    return 0;
}
