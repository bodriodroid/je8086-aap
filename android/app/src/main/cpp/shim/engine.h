/* Minimal engine.h compatible with the MPC wrapper's interface.
 *
 * src/dsp/je8086_engine.cpp includes "engine.h" from the MPC wrapper
 * (mpc-vst-plugins/wrapper). Ports without that wrapper (Android/AAP) use
 * this shim instead; it only declares the interface the engine implements,
 * so engine behaviour is unchanged. GPL-3.0, same as the rest of the repo.
 */
#pragma once

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct mpc_engine {
    void *(*create)(const char *data_dir);
    void (*destroy)(void *instance);
    void (*midi)(void *instance, const uint8_t *msg, int len);
    void (*set)(void *instance, const char *key, const char *value);
    int (*get)(void *instance, const char *key, char *buf, int buf_size);
    void (*render)(void *instance, int16_t *out_interleaved_stereo, int frames);
    void *reserved;
    void (*song_pos)(void *instance, double ppq, double bpm, int playing, int frames);
} mpc_engine_t;

const mpc_engine_t *mpc_engine(void);

#ifdef __cplusplus
}
#endif
