/*
 * See motion.h.
 */

#include "../include/motion.h"

#define WINDOW_US    1000000    /* still for this long: that is what the gyroscope reads at rest */
#define STILL_GYRO   0.0175f    /* rad/s from the lowest to the highest: nobody holds one that still */
#define STILL_ACCEL  0.03f      /* g */
#define BIAS_MOST    0.20f      /* rad/s: more is not an error of the sensor but a movement */
#define BIAS_EASE    0.25f
#define LEVEL_GAIN   1.0f       /* how fast gravity corrects what the gyroscope adds up to, 1/s */
#define GAP_US       100000     /* longer without a measurement: not taken for a movement */

static float root(float v)
{
    return __builtin_sqrtf(v);
}

/* While the controller lies still, whatever the gyroscope says is its error. */
static void learn_rest(Motion *m, const float gyro[3], const float accel[3], uint64_t now)
{
    bool still = true;

    for (int i = 0; i < 6; i++) {
        float v = i < 3 ? gyro[i] : accel[i - 3];
        if (!m->n || v < m->lo[i]) m->lo[i] = v;
        if (!m->n || v > m->hi[i]) m->hi[i] = v;
        if (m->hi[i] - m->lo[i] > (i < 3 ? STILL_GYRO : STILL_ACCEL)) still = false;
    }
    if (!still) {
        m->n = 0;
        return;
    }
    for (int i = 0; i < 3; i++) m->sum[i] = (m->n ? m->sum[i] : 0) + gyro[i];
    if (!m->n++) m->t_window = now;
    if (now - m->t_window < WINDOW_US || m->n < 20) return;
    for (int i = 0; i < 3; i++) {
        float rest = m->sum[i] / (float)m->n;
        if (rest > BIAS_MOST || rest < -BIAS_MOST) { m->n = 0; return; }
    }
    for (int i = 0; i < 3; i++)
        m->bias[i] += (m->sum[i] / (float)m->n - m->bias[i]) * (m->have_bias ? BIAS_EASE : 1.0f);
    m->have_bias = true;
    m->n = 0;
}

void motion_step(Motion *m, const float gyro[3], const float accel[3], uint64_t now)
{
    float w[3], *q = m->q, dt, g;

    if (!m->on) {
        q[0] = q[1] = q[2] = 0;
        q[3] = 1;
        m->on = true;
        m->t_last = now;
    }
    if (now - m->t_last > GAP_US) {
        m->t_last = now;
        m->n = 0;
    }
    dt = (float)(now - m->t_last) * 1e-6f;
    m->t_last = now;
    learn_rest(m, gyro, accel, now);
    for (int i = 0; i < 3; i++) {
        m->gyro[i] = w[i] = gyro[i] - m->bias[i];
        m->accel[i] = accel[i];
    }

    /* Where up is, by the accelerometer and by what is known so far. Only while it
     * feels little more than gravity. */
    g = root(accel[0] * accel[0] + accel[1] * accel[1] + accel[2] * accel[2]);
    if (g > 0.8f && g < 1.2f) {
        float ux = 2 * (q[0] * q[1] + q[3] * q[2]), uy = 1 - 2 * (q[0] * q[0] + q[2] * q[2]),
              uz = 2 * (q[1] * q[2] - q[3] * q[0]);
        float ax = accel[0] / g, ay = accel[1] / g, az = accel[2] / g;
        w[0] += LEVEL_GAIN * (ay * uz - az * uy);
        w[1] += LEVEL_GAIN * (az * ux - ax * uz);
        w[2] += LEVEL_GAIN * (ax * uy - ay * ux);
    }
    {
        float x = q[0], y = q[1], z = q[2], s = q[3], h = 0.5f * dt, len;
        q[0] += h * (s * w[0] + y * w[2] - z * w[1]);
        q[1] += h * (s * w[1] + z * w[0] - x * w[2]);
        q[2] += h * (s * w[2] + x * w[1] - y * w[0]);
        q[3] += h * (-x * w[0] - y * w[1] - z * w[2]);
        len = root(q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3]);
        if (!(len > 0.5f && len < 2.0f)) {      /* not a number: start again */
            q[0] = q[1] = q[2] = 0;
            q[3] = len = 1;
        }
        for (int i = 0; i < 4; i++) q[i] /= len;
    }
}
