// Minimal OpenFX filter fixture for Bucharest Lite adapter tests.
// Built as a CMake MODULE library into the test tree when BL_BUILD_OPENFX=ON.
//
// Part of Bucharest Lite, GNU General Public License v3.0+ (see LICENSE).
// OpenFX ABI declarations come from third_party/openfx (BSD-3-Clause, see
// third_party/openfx/LICENSE.md).

#include <cstdlib>
#include <cstring>

#include "ofxImageEffect.h"
#include "ofxPixels.h"

namespace {

OfxHost* gHost = nullptr;
OfxImageEffectSuiteV1* gEffectHost = nullptr;
OfxPropertySuiteV1* gPropHost = nullptr;
OfxParameterSuiteV1* gParamHost = nullptr;

struct InstanceData {
    OfxParamHandle gain{nullptr};
    OfxParamHandle offset{nullptr};
    OfxParamHandle enabled{nullptr};
    OfxImageClipHandle source{nullptr};
    OfxImageClipHandle output{nullptr};
};

OfxStatus describeInContext(OfxImageEffectHandle effect) {
    OfxPropertySetHandle props = nullptr;

    gEffectHost->clipDefine(effect, kOfxImageEffectOutputClipName, &props);
    gPropHost->propSetString(props, kOfxImageEffectPropSupportedComponents, 0,
                             kOfxImageComponentRGBA);

    gEffectHost->clipDefine(effect, kOfxImageEffectSimpleSourceClipName, &props);
    gPropHost->propSetString(props, kOfxImageEffectPropSupportedComponents, 0,
                             kOfxImageComponentRGBA);

    OfxParamSetHandle paramSet = nullptr;
    gEffectHost->getParamSet(effect, &paramSet);
    if (!paramSet) return kOfxStatFailed;

    OfxStatus status = gParamHost->paramDefine(paramSet, kOfxParamTypeDouble,
                                               "gain", &props);
    if (status != kOfxStatOK) return status;
    gPropHost->propSetString(props, kOfxPropLabel, 0, "Gain");
    gPropHost->propSetDouble(props, kOfxParamPropDefault, 0, 0.5);
    gPropHost->propSetDouble(props, kOfxParamPropMin, 0, 0.0);
    gPropHost->propSetDouble(props, kOfxParamPropMax, 0, 2.0);
    gPropHost->propSetDouble(props, kOfxParamPropDisplayMin, 0, 0.0);
    gPropHost->propSetDouble(props, kOfxParamPropDisplayMax, 0, 2.0);

    status = gParamHost->paramDefine(paramSet, kOfxParamTypeInteger, "offset",
                                     &props);
    if (status != kOfxStatOK) return status;
    gPropHost->propSetString(props, kOfxPropLabel, 0, "Offset");
    gPropHost->propSetInt(props, kOfxParamPropDefault, 0, 0);
    gPropHost->propSetInt(props, kOfxParamPropMin, 0, -128);
    gPropHost->propSetInt(props, kOfxParamPropMax, 0, 128);

    status = gParamHost->paramDefine(paramSet, kOfxParamTypeBoolean, "enabled",
                                     &props);
    if (status != kOfxStatOK) return status;
    gPropHost->propSetString(props, kOfxPropLabel, 0, "Enabled");
    gPropHost->propSetInt(props, kOfxParamPropDefault, 0, 1);

    return kOfxStatOK;
}

OfxStatus describe(OfxImageEffectHandle effect) {
    OfxPropertySetHandle effectProps = nullptr;
    gEffectHost->getPropertySet(effect, &effectProps);
    if (!effectProps) return kOfxStatFailed;

    gPropHost->propSetInt(effectProps, kOfxImageEffectPropSupportsMultipleClipDepths,
                          0, 0);
    gPropHost->propSetString(effectProps, kOfxImageEffectPropSupportedPixelDepths,
                             0, kOfxBitDepthByte);
    gPropHost->propSetString(effectProps, kOfxPropLabel, 0, "BL OFX Test Gain");
    gPropHost->propSetString(effectProps, kOfxImageEffectPluginPropGrouping, 0,
                             "Bucharest Lite Tests");
    gPropHost->propSetString(effectProps, kOfxImageEffectPropSupportedContexts,
                             0, kOfxImageEffectContextFilter);
    return kOfxStatOK;
}

OfxStatus createInstance(OfxImageEffectHandle effect) {
    OfxStatus status = kOfxStatOK;

    auto* data = static_cast<InstanceData*>(std::calloc(1, sizeof(InstanceData)));
    if (!data) return kOfxStatErrMemory;

    OfxPropertySetHandle effectProps = nullptr;
    gEffectHost->getPropertySet(effect, &effectProps);
    if (!effectProps) {
        std::free(data);
        return kOfxStatFailed;
    }
    gPropHost->propSetPointer(effectProps, kOfxPropInstanceData, 0, data);

    OfxParamSetHandle paramSet = nullptr;
    gEffectHost->getParamSet(effect, &paramSet);
    if (!paramSet) {
        std::free(data);
        return kOfxStatFailed;
    }
    status = gParamHost->paramGetHandle(paramSet, "gain", &data->gain, nullptr);
    if (status != kOfxStatOK) {
        std::free(data);
        return status;
    }
    status = gParamHost->paramGetHandle(paramSet, "offset", &data->offset, nullptr);
    if (status != kOfxStatOK) {
        std::free(data);
        return status;
    }
    status = gParamHost->paramGetHandle(paramSet, "enabled", &data->enabled, nullptr);
    if (status != kOfxStatOK) {
        std::free(data);
        return status;
    }

    gEffectHost->clipGetHandle(effect, kOfxImageEffectSimpleSourceClipName,
                               &data->source, nullptr);
    gEffectHost->clipGetHandle(effect, kOfxImageEffectOutputClipName,
                               &data->output, nullptr);
    return kOfxStatOK;
}

OfxStatus destroyInstance(OfxImageEffectHandle effect) {
    OfxPropertySetHandle effectProps = nullptr;
    gEffectHost->getPropertySet(effect, &effectProps);
    if (!effectProps) return kOfxStatOK;
    void* raw = nullptr;
    if (gPropHost->propGetPointer(effectProps, kOfxPropInstanceData, 0, &raw) ==
            kOfxStatOK &&
        raw) {
        std::free(raw);
        gPropHost->propSetPointer(effectProps, kOfxPropInstanceData, 0, nullptr);
    }
    return kOfxStatOK;
}

OfxStatus render(OfxImageEffectHandle effect, OfxPropertySetHandle inArgs,
                 OfxPropertySetHandle) {
    OfxPropertySetHandle effectProps = nullptr;
    gEffectHost->getPropertySet(effect, &effectProps);
    if (!effectProps) return kOfxStatFailed;

    void* raw = nullptr;
    if (gPropHost->propGetPointer(effectProps, kOfxPropInstanceData, 0, &raw) !=
            kOfxStatOK ||
        !raw) {
        return kOfxStatFailed;
    }
    auto* data = static_cast<InstanceData*>(raw);

    double time = 0.0;
    gPropHost->propGetDouble(inArgs, kOfxPropTime, 0, &time);
    double gain = 0.5;
    if (data->gain) {
        gParamHost->paramGetValueAtTime(data->gain, time, &gain);
    }
    int offset = 0;
    if (data->offset) {
        gParamHost->paramGetValueAtTime(data->offset, time, &offset);
    }
    int enabled = 1;
    if (data->enabled) {
        gParamHost->paramGetValueAtTime(data->enabled, time, &enabled);
    }

    OfxPropertySetHandle sourceImg = nullptr;
    OfxPropertySetHandle outputImg = nullptr;
    if (gEffectHost->clipGetImage(data->source, time, nullptr, &sourceImg) !=
            kOfxStatOK ||
        !sourceImg) {
        return kOfxStatFailed;
    }
    if (gEffectHost->clipGetImage(data->output, time, nullptr, &outputImg) !=
            kOfxStatOK ||
        !outputImg) {
        gEffectHost->clipReleaseImage(sourceImg);
        return kOfxStatFailed;
    }

    int srcRowBytes = 0, dstRowBytes = 0;
    OfxRectI srcRect{}, dstRect{};
    void* srcPtr = nullptr;
    void* dstPtr = nullptr;
    gPropHost->propGetInt(sourceImg, kOfxImagePropRowBytes, 0, &srcRowBytes);
    gPropHost->propGetIntN(sourceImg, kOfxImagePropBounds, 4, &srcRect.x1);
    gPropHost->propGetPointer(sourceImg, kOfxImagePropData, 0, &srcPtr);
    gPropHost->propGetInt(outputImg, kOfxImagePropRowBytes, 0, &dstRowBytes);
    gPropHost->propGetIntN(outputImg, kOfxImagePropBounds, 4, &dstRect.x1);
    gPropHost->propGetPointer(outputImg, kOfxImagePropData, 0, &dstPtr);

    const auto* src = static_cast<const OfxRGBAColourB*>(srcPtr);
    auto* dst = static_cast<OfxRGBAColourB*>(dstPtr);
    if (!src || !dst) {
        gEffectHost->clipReleaseImage(sourceImg);
        gEffectHost->clipReleaseImage(outputImg);
        return kOfxStatFailed;
    }

    const int width = dstRect.x2 - dstRect.x1;
    const int height = dstRect.y2 - dstRect.y1;
    const double factor = gain * 2.0;
    for (int y = 0; y < height; ++y) {
        const auto* srcRow = reinterpret_cast<const OfxRGBAColourB*>(
            reinterpret_cast<const char*>(src) + y * srcRowBytes);
        auto* dstRow = reinterpret_cast<OfxRGBAColourB*>(
            reinterpret_cast<char*>(dst) + y * dstRowBytes);
        for (int x = 0; x < width; ++x) {
            if (!enabled) {
                dstRow[x] = srcRow[x];
                continue;
            }
            const int r = static_cast<int>(srcRow[x].r * factor + 0.5) + offset;
            const int g = static_cast<int>(srcRow[x].g * factor + 0.5) + offset;
            const int b = static_cast<int>(srcRow[x].b * factor + 0.5) + offset;
            dstRow[x].r = static_cast<unsigned char>(r > 255 ? 255 : (r < 0 ? 0 : r));
            dstRow[x].g = static_cast<unsigned char>(g > 255 ? 255 : (g < 0 ? 0 : g));
            dstRow[x].b = static_cast<unsigned char>(b > 255 ? 255 : (b < 0 ? 0 : b));
            dstRow[x].a = srcRow[x].a;
        }
    }

    gEffectHost->clipReleaseImage(sourceImg);
    gEffectHost->clipReleaseImage(outputImg);
    return kOfxStatOK;
}

OfxStatus onLoad() {
    if (!gHost) return kOfxStatErrMissingHostFeature;
    gEffectHost = reinterpret_cast<OfxImageEffectSuiteV1*>(
        const_cast<void*>(gHost->fetchSuite(gHost->host, kOfxImageEffectSuite, 1)));
    gPropHost = reinterpret_cast<OfxPropertySuiteV1*>(
        const_cast<void*>(gHost->fetchSuite(gHost->host, kOfxPropertySuite, 1)));
    gParamHost = reinterpret_cast<OfxParameterSuiteV1*>(
        const_cast<void*>(gHost->fetchSuite(gHost->host, kOfxParameterSuite, 1)));
    if (!gEffectHost || !gPropHost || !gParamHost) {
        return kOfxStatErrMissingHostFeature;
    }
    return kOfxStatOK;
}

OfxStatus pluginMain(const char* action, const void* handle,
                     OfxPropertySetHandle inArgs, OfxPropertySetHandle outArgs) {
    OfxImageEffectHandle effect =
        reinterpret_cast<OfxImageEffectHandle>(const_cast<void*>(handle));
    if (std::strcmp(action, kOfxActionLoad) == 0) return onLoad();
    if (std::strcmp(action, kOfxActionDescribe) == 0) return describe(effect);
    if (std::strcmp(action, kOfxImageEffectActionDescribeInContext) == 0) {
        return describeInContext(effect);
    }
    if (std::strcmp(action, kOfxActionCreateInstance) == 0) {
        return createInstance(effect);
    }
    if (std::strcmp(action, kOfxActionDestroyInstance) == 0) {
        return destroyInstance(effect);
    }
    if (std::strcmp(action, kOfxImageEffectActionRender) == 0) {
        return render(effect, inArgs, outArgs);
    }
    return kOfxStatReplyDefault;
}

void setHost(OfxHost* host) { gHost = host; }

OfxPlugin gPlugin = {
    kOfxImageEffectPluginApi,
    1,
    "bl.test.ofx.gain",
    1,
    0,
    setHost,
    pluginMain,
};

} // namespace

extern "C" {

OfxPlugin* OfxGetPlugin(int nth) { return nth == 0 ? &gPlugin : nullptr; }

int OfxGetNumberOfPlugins(void) { return 1; }

} // extern "C"
