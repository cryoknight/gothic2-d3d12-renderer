#include "models.h"
#include <math.h>

namespace g2r {
static Float3 Xf(const float m[12], const float* p, float w) {
    return {m[0] * p[0] + m[1] * p[1] + m[2] * p[2] + m[3] * w, m[4] * p[0] + m[5] * p[1] + m[6] * p[2] + m[7] * w,
            m[8] * p[0] + m[9] * p[1] + m[10] * p[2] + m[11] * w};
}
Float3 SkinPosRef(const SkinVertex& v, const float (*nodes)[12], float fatness) {
    Float3 p = {0, 0, 0}, n = {0, 0, 0};
    for (int k = 0; k < 4; ++k) {
        if (v.weight[k] == 0) continue;
        const Float3 a = Xf(nodes[v.node[k]], v.local[k], 1), b = Xf(nodes[v.node[k]], v.localNrm[k], 0);
        p.x += v.weight[k] * a.x; p.y += v.weight[k] * a.y; p.z += v.weight[k] * a.z;
        n.x += v.weight[k] * b.x; n.y += v.weight[k] * b.y; n.z += v.weight[k] * b.z;
    }
    const float len = sqrtf(n.x * n.x + n.y * n.y + n.z * n.z);
    if (len > 1e-6f) {
        const float f = fatness * kFatnessScale / len;
        p.x += n.x * f; p.y += n.y * f; p.z += n.z * f;
    }
    return p;
}
}  // namespace g2r
