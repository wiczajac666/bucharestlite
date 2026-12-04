/*
 * Minimal LADSPA fixture for the Bucharest Lite host test.
 *
 * Exposes two descriptors:
 *   - "bl.test.stereo_gain" (UniqueID 91001): 2 audio in, 2 audio out, one
 *     "Gain" control port (0..2, default 1.0) multiplying every sample.
 *   - "bl.test.mono_gain"   (UniqueID 91002): 1 audio in, 1 audio out, same
 *     control. The host is expected to run one instance per channel.
 *
 * Gain 1.0 is identity, so a non-default value visibly changes the buffer.
 */

#include <ladspa.h>

#include <stdlib.h>

typedef struct {
    const LADSPA_Descriptor* descriptor;
    LADSPA_Data* gain;
    LADSPA_Data* in0;
    LADSPA_Data* in1;
    LADSPA_Data* out0;
    LADSPA_Data* out1;
} gain_instance_t;

static LADSPA_Handle instantiate(const LADSPA_Descriptor* descriptor,
                                 unsigned long sampleRate) {
    (void)sampleRate;
    gain_instance_t* instance = (gain_instance_t*)calloc(1, sizeof(*instance));
    if (instance) {
        instance->descriptor = descriptor;
        instance->gain = NULL;
    }
    return (LADSPA_Handle)instance;
}

static void connect_port(LADSPA_Handle handle, unsigned long port,
                         LADSPA_Data* data) {
    gain_instance_t* instance = (gain_instance_t*)handle;
    if (!instance) return;
    const int mono = instance->descriptor &&
                     instance->descriptor->UniqueID == 91002;
    if (mono) {
        switch (port) {
            case 0: instance->in0 = data; break;
            case 1: instance->out0 = data; break;
            case 2: instance->gain = data; break;
            default: break;
        }
        return;
    }
    switch (port) {
        case 0: instance->in0 = data; break;
        case 1: instance->in1 = data; break;
        case 2: instance->out0 = data; break;
        case 3: instance->out1 = data; break;
        case 4: instance->gain = data; break;
        default: break;
    }
}

static void activate(LADSPA_Handle handle) { (void)handle; }

static void run(LADSPA_Handle handle, unsigned long sampleCount) {
    gain_instance_t* instance = (gain_instance_t*)handle;
    if (!instance || !instance->in0 || !instance->out0) return;
    const LADSPA_Data gain =
        instance->gain ? *instance->gain : 1.0f;
    for (unsigned long i = 0; i < sampleCount; ++i) {
        instance->out0[i] = instance->in0[i] * gain;
    }
    if (instance->in1 && instance->out1) {
        for (unsigned long i = 0; i < sampleCount; ++i) {
            instance->out1[i] = instance->in1[i] * gain;
        }
    }
}

static void cleanup(LADSPA_Handle handle) { free(handle); }

static const LADSPA_PortDescriptor kStereoPorts[5] = {
    LADSPA_PORT_INPUT | LADSPA_PORT_AUDIO,
    LADSPA_PORT_INPUT | LADSPA_PORT_AUDIO,
    LADSPA_PORT_OUTPUT | LADSPA_PORT_AUDIO,
    LADSPA_PORT_OUTPUT | LADSPA_PORT_AUDIO,
    LADSPA_PORT_INPUT | LADSPA_PORT_CONTROL,
};

static const char* const kStereoNames[5] = {
    "In L", "In R", "Out L", "Out R", "Gain"};

static const LADSPA_PortRangeHint kStereoHints[5] = {
    {0, 0.0f, 0.0f},
    {0, 0.0f, 0.0f},
    {0, 0.0f, 0.0f},
    {0, 0.0f, 0.0f},
    {LADSPA_HINT_BOUNDED_BELOW | LADSPA_HINT_BOUNDED_ABOVE |
         LADSPA_HINT_DEFAULT_1,
     0.0f, 2.0f},
};

static const LADSPA_PortDescriptor kMonoPorts[3] = {
    LADSPA_PORT_INPUT | LADSPA_PORT_AUDIO,
    LADSPA_PORT_OUTPUT | LADSPA_PORT_AUDIO,
    LADSPA_PORT_INPUT | LADSPA_PORT_CONTROL,
};

static const char* const kMonoNames[3] = {"In", "Out", "Gain"};

static const LADSPA_PortRangeHint kMonoHints[3] = {
    {0, 0.0f, 0.0f},
    {0, 0.0f, 0.0f},
    {LADSPA_HINT_BOUNDED_BELOW | LADSPA_HINT_BOUNDED_ABOVE |
         LADSPA_HINT_DEFAULT_1,
     0.0f, 2.0f},
};

static const LADSPA_Descriptor kStereoDescriptor = {
    91001,
    "bl_test_stereo_gain",
    LADSPA_PROPERTY_HARD_RT_CAPABLE,
    "Bucharest Lite Stereo Gain",
    "Bucharest Lite test suite",
    "Stereo gain fixture (identity at 1.0).",
    5,
    kStereoPorts,
    kStereoNames,
    kStereoHints,
    nullptr,
    instantiate,
    connect_port,
    activate,
    run,
    nullptr, /* run_adding */
    nullptr, /* set_run_adding_gain */
    nullptr, /* deactivate */
    cleanup,
};

static const LADSPA_Descriptor kMonoDescriptor = {
    91002,
    "bl_test_mono_gain",
    LADSPA_PROPERTY_HARD_RT_CAPABLE,
    "Bucharest Lite Mono Gain",
    "Bucharest Lite test suite",
    "Mono gain fixture (identity at 1.0).",
    3,
    kMonoPorts,
    kMonoNames,
    kMonoHints,
    nullptr,
    instantiate,
    connect_port,
    activate,
    run,
    nullptr, /* run_adding */
    nullptr, /* set_run_adding_gain */
    nullptr, /* deactivate */
    cleanup,
};

const LADSPA_Descriptor* ladspa_descriptor(unsigned long index) {
    if (index == 0) return &kStereoDescriptor;
    if (index == 1) return &kMonoDescriptor;
    return nullptr;
}
