/* 볼록 껍질 쌍의 겹침 검사. x 축 정렬로 후보를 추리고 GJK 로 판정한다.
 *   gcc -O2 -shared -fPIC -o gjk.so gjk.c -lm
 */
#include <math.h>
#include <stdlib.h>

typedef struct { double x, y, z; } V;

static V sub(V a, V b) { V r = {a.x - b.x, a.y - b.y, a.z - b.z}; return r; }
static V neg(V a) { V r = {-a.x, -a.y, -a.z}; return r; }
static double dot(V a, V b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
static V cross(V a, V b) { V r = {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; return r; }

static V far_point(const double *p, int n, V d) {
    int best = 0;
    double bv = -1e300;
    for (int i = 0; i < n; i++) {
        double v = p[3 * i] * d.x + p[3 * i + 1] * d.y + p[3 * i + 2] * d.z;
        if (v > bv) { bv = v; best = i; }
    }
    V r = {p[3 * best], p[3 * best + 1], p[3 * best + 2]};
    return r;
}

static V support(const double *a, int na, const double *b, int nb, V d) {
    return sub(far_point(a, na, d), far_point(b, nb, neg(d)));
}

/* s[0] 이 가장 최근 점이다. 원점을 감싸면 1. */
static int line(V *s, int *n, V *d) {
    V a = s[0], b = s[1], ab = sub(b, a), ao = neg(a);
    if (dot(ab, ao) > 0) {
        *d = cross(cross(ab, ao), ab);
    } else {
        *n = 1;
        *d = ao;
    }
    return 0;
}

static int triangle(V *s, int *n, V *d) {
    V a = s[0], b = s[1], c = s[2];
    V ab = sub(b, a), ac = sub(c, a), ao = neg(a), abc = cross(ab, ac);
    if (dot(cross(abc, ac), ao) > 0) {
        if (dot(ac, ao) > 0) {
            s[1] = c; *n = 2;
            *d = cross(cross(ac, ao), ac);
            return 0;
        }
        *n = 2;
        return line(s, n, d);
    }
    if (dot(cross(ab, abc), ao) > 0) {
        *n = 2;
        return line(s, n, d);
    }
    if (dot(abc, ao) > 0) {
        *d = abc;
    } else {
        s[1] = c; s[2] = b;
        *d = neg(abc);
    }
    return 0;
}

static int tetra(V *s, int *n, V *d) {
    V a = s[0], b = s[1], c = s[2], e = s[3];
    V ab = sub(b, a), ac = sub(c, a), ae = sub(e, a), ao = neg(a);
    if (dot(cross(ab, ac), ao) > 0) { *n = 3; return triangle(s, n, d); }
    if (dot(cross(ac, ae), ao) > 0) { s[1] = c; s[2] = e; *n = 3; return triangle(s, n, d); }
    if (dot(cross(ae, ab), ao) > 0) { s[1] = e; s[2] = b; *n = 3; return triangle(s, n, d); }
    return 1;
}

int gjk_pair(const double *a, int na, const double *b, int nb) {
    V ca = {0, 0, 0}, cb = {0, 0, 0};
    for (int i = 0; i < na; i++) { ca.x += a[3 * i]; ca.y += a[3 * i + 1]; ca.z += a[3 * i + 2]; }
    for (int i = 0; i < nb; i++) { cb.x += b[3 * i]; cb.y += b[3 * i + 1]; cb.z += b[3 * i + 2]; }
    V d = {ca.x / na - cb.x / nb, ca.y / na - cb.y / nb, ca.z / na - cb.z / nb};
    if (dot(d, d) < 1e-20) { d.x = 1; d.y = 0; d.z = 0; }
    V s[4];
    int n = 1;
    s[0] = support(a, na, b, nb, d);
    d = neg(s[0]);
    for (int it = 0; it < 64; it++) {
        if (dot(d, d) < 1e-22) return 1;
        V p = support(a, na, b, nb, d);
        if (dot(p, d) <= 0) return 0;
        for (int k = n; k > 0; k--) s[k] = s[k - 1];
        s[0] = p;
        n++;
        int hit = n == 2 ? line(s, &n, &d) : n == 3 ? triangle(s, &n, &d) : tetra(s, &n, &d);
        if (hit) return 1;
    }
    return 0;
}

static const double *g_key;
static int by_key(const void *a, const void *b) {
    double d = g_key[*(const int *)a] - g_key[*(const int *)b];
    return d < 0 ? -1 : d > 0;
}

/* pts: 모든 껍질의 점, offs: 껍질별 시작 점 번호 (nh+1 개), group: 같은 값끼리는 검사하지 않음,
 * dyn: 둘 다 0 인 쌍은 건너뜀. 겹치는 쌍을 out 에 (i, j) 로 적고 개수를 돌려준다. */
int find_overlaps(const double *pts, const int *offs, int nh, const int *group, const unsigned char *dyn,
                  int *out, int max_out) {
    double *box = malloc(sizeof(double) * 6 * nh);
    double *minx = malloc(sizeof(double) * nh);
    int *order = malloc(sizeof(int) * nh);
    for (int h = 0; h < nh; h++) {
        double *b = box + 6 * h;
        b[0] = b[1] = b[2] = 1e300;
        b[3] = b[4] = b[5] = -1e300;
        for (int i = offs[h]; i < offs[h + 1]; i++)
            for (int k = 0; k < 3; k++) {
                double v = pts[3 * i + k];
                if (v < b[k]) b[k] = v;
                if (v > b[3 + k]) b[3 + k] = v;
            }
        minx[h] = b[0];
        order[h] = h;
    }
    g_key = minx;
    qsort(order, nh, sizeof(int), by_key);
    int count = 0;
    for (int u = 0; u < nh; u++) {
        int i = order[u];
        const double *bi = box + 6 * i;
        for (int w = u + 1; w < nh; w++) {
            int j = order[w];
            const double *bj = box + 6 * j;
            if (bj[0] > bi[3]) break;
            if (group[i] == group[j] || !(dyn[i] | dyn[j])) continue;
            if (bj[1] > bi[4] || bi[1] > bj[4] || bj[2] > bi[5] || bi[2] > bj[5]) continue;
            if (!gjk_pair(pts + 3 * offs[i], offs[i + 1] - offs[i], pts + 3 * offs[j], offs[j + 1] - offs[j])) continue;
            if (count < max_out) { out[2 * count] = i; out[2 * count + 1] = j; }
            count++;
        }
    }
    free(box); free(minx); free(order);
    return count;
}
