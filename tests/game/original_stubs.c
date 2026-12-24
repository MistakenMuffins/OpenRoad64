// Functions the original files need to link but no test reaches yet. They stop the
// program, so a test can't pass by comparing with a stand-in.

#include <stdlib.h>

float __sinf(float angle) {
    (void)angle;
    abort();
}

float __cosf(float angle) {
    (void)angle;
    abort();
}

float RR_atan2Fast(float y, float x) {
    (void)y;
    (void)x;
    abort();
}
