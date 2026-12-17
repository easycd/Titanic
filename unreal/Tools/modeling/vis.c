/* 바깥에서 보이는 삼각형 찾기. 한 방향에서 직교 투영해 깊이 버퍼를 채우고, 맨 앞에 그려진 삼각형마다
   앞면으로 보인 화소 수와 뒷면으로 보인 화소 수를 센다. import_cars.py 가 여러 방향으로 부른다. */
#include <stdlib.h>
#include <math.h>

#ifdef _WIN32
__declspec(dllexport)
#endif
void visible(const float* xyz, const int* tri, int ntri, int size, int* front, int* back)
{
    /* xyz: 화면 좌표로 옮긴 정점 (x, y 는 화소, z 는 가까울수록 작다) */
    float* depth = (float*)malloc(sizeof(float) * size * size);
    int* id = (int*)malloc(sizeof(int) * size * size);
    for (int i = 0; i < size * size; ++i) { depth[i] = 1e30f; id[i] = -1; }
    for (int t = 0; t < ntri; ++t)
    {
        const float* a = xyz + 3 * tri[3 * t];
        const float* b = xyz + 3 * tri[3 * t + 1];
        const float* c = xyz + 3 * tri[3 * t + 2];
        float area = (b[0] - a[0]) * (c[1] - a[1]) - (b[1] - a[1]) * (c[0] - a[0]);
        if (fabsf(area) < 1e-9f) continue;
        float fx0 = fminf(a[0], fminf(b[0], c[0])), fx1 = fmaxf(a[0], fmaxf(b[0], c[0]));
        float fy0 = fminf(a[1], fminf(b[1], c[1])), fy1 = fmaxf(a[1], fmaxf(b[1], c[1]));
        int x0 = (int)floorf(fx0), x1 = (int)ceilf(fx1), y0 = (int)floorf(fy0), y1 = (int)ceilf(fy1);
        if (x0 < 0) x0 = 0; if (y0 < 0) y0 = 0; if (x1 > size - 1) x1 = size - 1; if (y1 > size - 1) y1 = size - 1;
        float inv = 1.0f / area;
        for (int y = y0; y <= y1; ++y)
        {
            for (int x = x0; x <= x1; ++x)
            {
                float px = x + 0.5f, py = y + 0.5f;
                float w0 = ((b[0] - px) * (c[1] - py) - (b[1] - py) * (c[0] - px)) * inv;
                float w1 = ((c[0] - px) * (a[1] - py) - (c[1] - py) * (a[0] - px)) * inv;
                float w2 = 1.0f - w0 - w1;
                if (w0 < 0 || w1 < 0 || w2 < 0) continue;
                float z = w0 * a[2] + w1 * b[2] + w2 * c[2];
                int k = y * size + x;
                if (z < depth[k]) { depth[k] = z; id[k] = area > 0 ? t : -t - 2; }
            }
        }
    }
    for (int i = 0; i < size * size; ++i)
    {
        if (id[i] >= 0) front[id[i]]++;
        else if (id[i] < -1) back[-id[i] - 2]++;
    }
    free(depth);
    free(id);
}
