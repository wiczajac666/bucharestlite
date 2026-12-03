/*
 * Minimal frei0r filter fixture for the Bucharest Lite adapter test.
 *
 * The plugin multiplies the B/G/R channels by (2 * gain); gain defaults to
 * 0.5 (identity) and is exposed as a single double parameter. Alpha is passed
 * through, so a non-default parameter visibly changes BGRA frames.
 */

#include <frei0r.h>

#include <stdint.h>
#include <stdlib.h>

typedef struct {
    unsigned int width;
    unsigned int height;
    double gain;
} tint_instance_t;

static unsigned char clamp_byte(double value) {
    if (value < 0.0) return 0;
    if (value > 255.0) return 255;
    return (unsigned char)(value + 0.5);
}

int f0r_init(void) { return 1; }

void f0r_deinit(void) {}

void f0r_get_plugin_info(f0r_plugin_info_t* info) {
    if (!info) return;
    info->name = "bl.test.tint";
    info->author = "Bucharest Lite test suite";
    info->plugin_type = F0R_PLUGIN_TYPE_FILTER;
    info->color_model = F0R_COLOR_MODEL_BGRA8888;
    info->frei0r_version = FREI0R_MAJOR_VERSION;
    info->major_version = 1;
    info->minor_version = 0;
    info->num_params = 1;
    info->explanation = "Fixture filter: multiplies colour channels by 2*gain.";
}

void f0r_get_param_info(f0r_param_info_t* info, int param_index) {
    if (!info) return;
    if (param_index == 0) {
        info->name = "Gain";
        info->type = F0R_PARAM_DOUBLE;
        info->explanation = "0.5 is identity; 1.0 doubles the colour channels.";
    }
}

f0r_instance_t f0r_construct(unsigned int width, unsigned int height) {
    tint_instance_t* instance = (tint_instance_t*)calloc(1, sizeof(*instance));
    if (!instance) return 0;
    instance->width = width;
    instance->height = height;
    instance->gain = 0.5;
    return (f0r_instance_t)instance;
}

void f0r_destruct(f0r_instance_t instance) {
    free(instance);
}

void f0r_set_param_value(f0r_instance_t instance, f0r_param_t param,
                         int param_index) {
    tint_instance_t* tint = (tint_instance_t*)instance;
    if (!tint || !param || param_index != 0) return;
    tint->gain = *(const f0r_param_double*)param;
}

void f0r_get_param_value(f0r_instance_t instance, f0r_param_t param,
                         int param_index) {
    tint_instance_t* tint = (tint_instance_t*)instance;
    if (!tint || !param || param_index != 0) return;
    *(f0r_param_double*)param = tint->gain;
}

void f0r_update(f0r_instance_t instance, double time, const uint32_t* inframe,
                uint32_t* outframe) {
    tint_instance_t* tint = (tint_instance_t*)instance;
    (void)time;
    if (!tint || !inframe || !outframe) return;

    const unsigned char* src = (const unsigned char*)inframe;
    unsigned char* dst = (unsigned char*)outframe;
    const double factor = tint->gain * 2.0;
    const size_t bytes = (size_t)tint->width * tint->height * 4;

    for (size_t i = 0; i < bytes; i += 4) {
        dst[i + 0] = clamp_byte(src[i + 0] * factor);
        dst[i + 1] = clamp_byte(src[i + 1] * factor);
        dst[i + 2] = clamp_byte(src[i + 2] * factor);
        dst[i + 3] = src[i + 3];
    }
}
