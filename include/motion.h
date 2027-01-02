/*
 * Motion sensors of a controller, made into what the PS5 takes: the gyroscope without
 * what it reads at rest, and how the controller is held, worked out from both sensors.
 *
 * Axes as Sony's controllers have them: +X to the right, +Y up out of the buttons,
 * +Z toward the player. Lying on a table the accelerometer reads (0, +1, 0) g.
 */

#ifndef MOTION_H
#define MOTION_H

#include <stdbool.h>
#include <stdint.h>

typedef struct {
    bool     on;                /* something was measured */
    uint64_t t_last, t_window;  /* us */
    float    q[4];              /* x y z w, w = 1 when it was held level at the start */
    float    bias[3];           /* rad/s at rest */
    bool     have_bias;
    float    gyro[3], accel[3]; /* rad/s without the bias, g */
    float    lo[6], hi[6], sum[3];
    int      n;
} Motion;

/* One measurement: gyro in rad/s, accel in g. */
void motion_step(Motion *m, const float gyro[3], const float accel[3], uint64_t now_us);

#endif /* MOTION_H */
