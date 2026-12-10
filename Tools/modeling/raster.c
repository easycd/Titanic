// 미리보기용 z-버퍼 래스터라이저. 화면 좌표로 변환된 삼각형을 받는다.
#include <math.h>
#include <stdint.h>

static inline float edge(float ax, float ay, float bx, float by, float px, float py) {
    return (bx - ax) * (py - ay) - (by - ay) * (px - ax);
}

// tris: n*9 (x,y,z 화면좌표, z 는 깊이), cols: n*12 (꼭짓점마다 r,g,b,a), color: w*h*3, depth: w*h
void raster(const float *tris, const float *cols, int n, float *color, float *depth, int w, int h, int blend) {
    for (int i = 0; i < n; i++) {
        const float *t = tris + i * 9;
        const float *c = cols + i * 12;
        float x0 = t[0], y0 = t[1], z0 = t[2], x1 = t[3], y1 = t[4], z1 = t[5], x2 = t[6], y2 = t[7], z2 = t[8];
        float area = edge(x0, y0, x1, y1, x2, y2);
        if (fabsf(area) < 1e-9f) continue;
        int minx = (int)floorf(fminf(x0, fminf(x1, x2))), maxx = (int)ceilf(fmaxf(x0, fmaxf(x1, x2)));
        int miny = (int)floorf(fminf(y0, fminf(y1, y2))), maxy = (int)ceilf(fmaxf(y0, fmaxf(y1, y2)));
        if (minx < 0) minx = 0;
        if (miny < 0) miny = 0;
        if (maxx > w - 1) maxx = w - 1;
        if (maxy > h - 1) maxy = h - 1;
        float inv = 1.0f / area;
        for (int y = miny; y <= maxy; y++) {
            for (int x = minx; x <= maxx; x++) {
                float px = x + 0.5f, py = y + 0.5f;
                float w0 = edge(x1, y1, x2, y2, px, py) * inv;
                float w1 = edge(x2, y2, x0, y0, px, py) * inv;
                float w2 = 1.0f - w0 - w1;
                if (w0 < 0 || w1 < 0 || w2 < 0) continue;
                float z = w0 * z0 + w1 * z1 + w2 * z2;
                int k = y * w + x;
                if (z >= depth[k]) continue;
                float r = w0 * c[0] + w1 * c[4] + w2 * c[8];
                float g = w0 * c[1] + w1 * c[5] + w2 * c[9];
                float b = w0 * c[2] + w1 * c[6] + w2 * c[10];
                if (blend) {
                    float a = c[3];
                    color[k * 3] = color[k * 3] * (1 - a) + r * a;
                    color[k * 3 + 1] = color[k * 3 + 1] * (1 - a) + g * a;
                    color[k * 3 + 2] = color[k * 3 + 2] * (1 - a) + b * a;
                } else {
                    depth[k] = z;
                    color[k * 3] = r;
                    color[k * 3 + 1] = g;
                    color[k * 3 + 2] = b;
                }
            }
        }
    }
}
