#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <string.h>
#include "world_frame.h"
#include "g2_addresses.h"

// zMAT4 is row-major with column vectors (position in column 3; columns 0..2 = right, up, at). The camera's view
// is its inverse; D3D wants row vectors, i.e. the transpose: V[k][j] = R[k][j] for the rotation and row 3 = -t * R.
bool WorldViewFromCamera(const void* camera, float view[16]) {
    float t[16];
    __try {
        const uint8_t* vob = *(const uint8_t* const*)((const uint8_t*)camera + g2::Cam_ConnectedVob);
        if (!vob) return false;
        memcpy(t, vob + g2::Vob_TrafoObjToWorld, sizeof(t));
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
    const float pos[3] = {t[3], t[7], t[11]};
    for (int k = 0; k < 3; ++k)
        for (int j = 0; j < 3; ++j) view[k * 4 + j] = t[k * 4 + j];
    for (int j = 0; j < 3; ++j) {
        view[j * 4 + 3] = 0;
        view[12 + j] = -(pos[0] * t[0 * 4 + j] + pos[1] * t[1 * 4 + j] + pos[2] * t[2 * 4 + j]);
    }
    view[15] = 1;
    return true;
}
