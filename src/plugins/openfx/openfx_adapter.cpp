#include <bl_plugins/openfx_adapter.hpp>

#include <bl_core/logger.hpp>
#include <bl_render/effect.hpp>

#include <ofxCore.h>
#include <ofxImageEffect.h>
#include <ofxParam.h>
#include <ofxProperty.h>

#include <algorithm>
#include <cstdarg>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <dlfcn.h>
#include <dirent.h>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <sys/stat.h>
#include <unordered_map>
#include <vector>

namespace bl {

#ifdef BL_BUILD_OPENFX

namespace {

constexpr uint32_t kHandleMagic = 0x424c4f58u; // 'BLOX'
constexpr const char* kOpenFXPrefix = "openfx.";

// ---------------------------------------------------------------------------
// Host property storage
// ---------------------------------------------------------------------------

enum class PropKind { Int, Double, String, Pointer };

struct PropValue {
    PropKind kind{PropKind::Int};
    std::vector<int> ints{1, 0};
    std::vector<double> doubles{1, 0.0};
    std::vector<std::string> strings{1, ""};
    std::vector<void*> pointers{1, nullptr};
};

struct PropertySet {
    std::unordered_map<std::string, PropValue> values;

    PropValue* find(const std::string& name) {
        auto it = values.find(name);
        return it == values.end() ? nullptr : &it->second;
    }

    const PropValue* find(const std::string& name) const {
        auto it = values.find(name);
        return it == values.end() ? nullptr : &it->second;
    }

    void setInt(const std::string& name, int index, int value) {
        PropValue& p = values[name];
        p.kind = PropKind::Int;
        if (static_cast<int>(p.ints.size()) <= index) p.ints.resize(index + 1, 0);
        p.ints[index] = value;
    }
    void setDouble(const std::string& name, int index, double value) {
        PropValue& p = values[name];
        p.kind = PropKind::Double;
        if (static_cast<int>(p.doubles.size()) <= index) p.doubles.resize(index + 1, 0.0);
        p.doubles[index] = value;
    }
    void setString(const std::string& name, int index, const std::string& value) {
        PropValue& p = values[name];
        p.kind = PropKind::String;
        if (static_cast<int>(p.strings.size()) <= index) p.strings.resize(index + 1);
        p.strings[index] = value;
    }
    void setPointer(const std::string& name, int index, void* value) {
        PropValue& p = values[name];
        p.kind = PropKind::Pointer;
        if (static_cast<int>(p.pointers.size()) <= index) p.pointers.resize(index + 1, nullptr);
        p.pointers[index] = value;
    }
    void setInts(const std::string& name, const int* values, int count) {
        for (int i = 0; i < count; ++i) setInt(name, i, values[i]);
    }
    void setDoubles(const std::string& name, const double* values, int count) {
        for (int i = 0; i < count; ++i) setDouble(name, i, values[i]);
    }
    void setStrings(const std::string& name, const char* const* values, int count) {
        for (int i = 0; i < count; ++i) setString(name, i, values[i] ? values[i] : "");
    }
};

// ---------------------------------------------------------------------------
// Handles exposed to plugins
// ---------------------------------------------------------------------------

struct EffectBase {
    uint32_t magic{kHandleMagic};
    bool instance{false};
    PropertySet props;
};

struct ParamDef {
    uint32_t magic{kHandleMagic};
    std::string name;
    std::string type;
    PropertySet props;
    double dbl{0.0};
    int integer{0};
    bool boolean{false};
    std::string text;
};

struct EffectInstance;

struct ClipDef {
    uint32_t magic{kHandleMagic};
    std::string name;
    PropertySet props;
    EffectInstance* owner{nullptr};
};

struct EffectDescriptor : EffectBase {
    EffectDescriptor() { instance = false; }
    std::vector<std::unique_ptr<ParamDef>> params;
    std::vector<std::unique_ptr<ClipDef>> clips;

    ParamDef* findParam(const std::string& name) {
        for (auto& p : params) {
            if (p->name == name) return p.get();
        }
        return nullptr;
    }
};

struct EffectInstance : EffectBase {
    EffectInstance() { instance = true; }
    std::vector<std::unique_ptr<ParamDef>> params;
    std::vector<std::unique_ptr<ClipDef>> clips;
    PropertySet* inputImage{nullptr};
    PropertySet* outputImage{nullptr};

    ParamDef* findParam(const std::string& name) {
        for (auto& p : params) {
            if (p->name == name) return p.get();
        }
        return nullptr;
    }
    ClipDef* findClip(const std::string& name) {
        for (auto& c : clips) {
            if (c->name == name) return c.get();
        }
        return nullptr;
    }
};

EffectBase* asBase(void* handle) {
    auto* base = reinterpret_cast<EffectBase*>(handle);
    if (!base || base->magic != kHandleMagic) return nullptr;
    return base;
}

ParamDef* asParam(void* handle) {
    auto* p = reinterpret_cast<ParamDef*>(handle);
    if (!p || p->magic != kHandleMagic) return nullptr;
    return p;
}

ClipDef* asClip(void* handle) {
    auto* c = reinterpret_cast<ClipDef*>(handle);
    if (!c || c->magic != kHandleMagic) return nullptr;
    return c;
}

// ---------------------------------------------------------------------------
// Property suite (host side)
// ---------------------------------------------------------------------------

OfxStatus propSetPointer(OfxPropertySetHandle h, const char* property, int index, void* value) {
    auto* ps = reinterpret_cast<PropertySet*>(h);
    if (!ps || !property || index < 0) return kOfxStatErrBadHandle;
    ps->setPointer(property, index, value);
    return kOfxStatOK;
}
OfxStatus propSetString(OfxPropertySetHandle h, const char* property, int index, const char* value) {
    auto* ps = reinterpret_cast<PropertySet*>(h);
    if (!ps || !property || index < 0) return kOfxStatErrBadHandle;
    ps->setString(property, index, value ? value : "");
    return kOfxStatOK;
}
OfxStatus propSetDouble(OfxPropertySetHandle h, const char* property, int index, double value) {
    auto* ps = reinterpret_cast<PropertySet*>(h);
    if (!ps || !property || index < 0) return kOfxStatErrBadHandle;
    ps->setDouble(property, index, value);
    return kOfxStatOK;
}
OfxStatus propSetInt(OfxPropertySetHandle h, const char* property, int index, int value) {
    auto* ps = reinterpret_cast<PropertySet*>(h);
    if (!ps || !property || index < 0) return kOfxStatErrBadHandle;
    ps->setInt(property, index, value);
    return kOfxStatOK;
}
OfxStatus propSetPointerN(OfxPropertySetHandle h, const char* property, int count, void* const* value) {
    auto* ps = reinterpret_cast<PropertySet*>(h);
    if (!ps || !property || count < 0 || !value) return kOfxStatErrBadHandle;
    for (int i = 0; i < count; ++i) ps->setPointer(property, i, value[i]);
    return kOfxStatOK;
}
OfxStatus propSetStringN(OfxPropertySetHandle h, const char* property, int count, const char* const* value) {
    auto* ps = reinterpret_cast<PropertySet*>(h);
    if (!ps || !property || count < 0 || !value) return kOfxStatErrBadHandle;
    ps->setStrings(property, value, count);
    return kOfxStatOK;
}
OfxStatus propSetDoubleN(OfxPropertySetHandle h, const char* property, int count, const double* value) {
    auto* ps = reinterpret_cast<PropertySet*>(h);
    if (!ps || !property || count < 0 || !value) return kOfxStatErrBadHandle;
    ps->setDoubles(property, value, count);
    return kOfxStatOK;
}
OfxStatus propSetIntN(OfxPropertySetHandle h, const char* property, int count, const int* value) {
    auto* ps = reinterpret_cast<PropertySet*>(h);
    if (!ps || !property || count < 0 || !value) return kOfxStatErrBadHandle;
    ps->setInts(property, value, count);
    return kOfxStatOK;
}
OfxStatus propGetPointer(OfxPropertySetHandle h, const char* property, int index, void** value) {
    auto* ps = reinterpret_cast<PropertySet*>(h);
    if (!ps || !property || !value) return kOfxStatErrBadHandle;
    PropValue* p = ps->find(property);
    if (!p || p->kind != PropKind::Pointer || index < 0 ||
        static_cast<size_t>(index) >= p->pointers.size()) {
        return kOfxStatErrUnknown;
    }
    *value = p->pointers[index];
    return kOfxStatOK;
}
OfxStatus propGetString(OfxPropertySetHandle h, const char* property, int index, char** value) {
    auto* ps = reinterpret_cast<PropertySet*>(h);
    if (!ps || !property || !value) return kOfxStatErrBadHandle;
    PropValue* p = ps->find(property);
    if (!p || p->kind != PropKind::String || index < 0 ||
        static_cast<size_t>(index) >= p->strings.size()) {
        return kOfxStatErrUnknown;
    }
    *value = const_cast<char*>(p->strings[index].c_str());
    return kOfxStatOK;
}
OfxStatus propGetDouble(OfxPropertySetHandle h, const char* property, int index, double* value) {
    auto* ps = reinterpret_cast<PropertySet*>(h);
    if (!ps || !property || !value) return kOfxStatErrBadHandle;
    PropValue* p = ps->find(property);
    if (!p || p->kind != PropKind::Double || index < 0 ||
        static_cast<size_t>(index) >= p->doubles.size()) {
        return kOfxStatErrUnknown;
    }
    *value = p->doubles[index];
    return kOfxStatOK;
}
OfxStatus propGetInt(OfxPropertySetHandle h, const char* property, int index, int* value) {
    auto* ps = reinterpret_cast<PropertySet*>(h);
    if (!ps || !property || !value) return kOfxStatErrBadHandle;
    PropValue* p = ps->find(property);
    if (!p || p->kind != PropKind::Int || index < 0 ||
        static_cast<size_t>(index) >= p->ints.size()) {
        return kOfxStatErrUnknown;
    }
    *value = p->ints[index];
    return kOfxStatOK;
}
OfxStatus propGetPointerN(OfxPropertySetHandle h, const char* property, int count, void** value) {
    auto* ps = reinterpret_cast<PropertySet*>(h);
    if (!ps || !property || !value || count < 0) return kOfxStatErrBadHandle;
    PropValue* p = ps->find(property);
    if (!p || p->kind != PropKind::Pointer ||
        static_cast<int>(p->pointers.size()) < count) {
        return kOfxStatErrUnknown;
    }
    for (int i = 0; i < count; ++i) value[i] = p->pointers[i];
    return kOfxStatOK;
}
OfxStatus propGetStringN(OfxPropertySetHandle h, const char* property, int count, char** value) {
    auto* ps = reinterpret_cast<PropertySet*>(h);
    if (!ps || !property || !value || count < 0) return kOfxStatErrBadHandle;
    PropValue* p = ps->find(property);
    if (!p || p->kind != PropKind::String ||
        static_cast<int>(p->strings.size()) < count) {
        return kOfxStatErrUnknown;
    }
    for (int i = 0; i < count; ++i) {
        value[i] = const_cast<char*>(p->strings[i].c_str());
    }
    return kOfxStatOK;
}
OfxStatus propGetDoubleN(OfxPropertySetHandle h, const char* property, int count, double* value) {
    auto* ps = reinterpret_cast<PropertySet*>(h);
    if (!ps || !property || !value || count < 0) return kOfxStatErrBadHandle;
    PropValue* p = ps->find(property);
    if (!p || p->kind != PropKind::Double ||
        static_cast<int>(p->doubles.size()) < count) {
        return kOfxStatErrUnknown;
    }
    for (int i = 0; i < count; ++i) value[i] = p->doubles[i];
    return kOfxStatOK;
}
OfxStatus propGetIntN(OfxPropertySetHandle h, const char* property, int count, int* value) {
    auto* ps = reinterpret_cast<PropertySet*>(h);
    if (!ps || !property || !value || count < 0) return kOfxStatErrBadHandle;
    PropValue* p = ps->find(property);
    if (!p || p->kind != PropKind::Int ||
        static_cast<int>(p->ints.size()) < count) {
        return kOfxStatErrUnknown;
    }
    for (int i = 0; i < count; ++i) value[i] = p->ints[i];
    return kOfxStatOK;
}
OfxStatus propReset(OfxPropertySetHandle h, const char* property) {
    auto* ps = reinterpret_cast<PropertySet*>(h);
    if (!ps || !property) return kOfxStatErrBadHandle;
    ps->values.erase(property);
    return kOfxStatOK;
}
OfxStatus propGetDimension(OfxPropertySetHandle h, const char* property, int* count) {
    auto* ps = reinterpret_cast<PropertySet*>(h);
    if (!ps || !property || !count) return kOfxStatErrBadHandle;
    PropValue* p = ps->find(property);
    if (!p) return kOfxStatErrUnknown;
    switch (p->kind) {
        case PropKind::Int: *count = static_cast<int>(p->ints.size()); break;
        case PropKind::Double: *count = static_cast<int>(p->doubles.size()); break;
        case PropKind::String: *count = static_cast<int>(p->strings.size()); break;
        case PropKind::Pointer: *count = static_cast<int>(p->pointers.size()); break;
    }
    return kOfxStatOK;
}

// ---------------------------------------------------------------------------
// Image effect suite (host side)
// ---------------------------------------------------------------------------

OfxStatus effectGetPropertySet(OfxImageEffectHandle h, OfxPropertySetHandle* propHandle) {
    EffectBase* base = asBase(h);
    if (!base || !propHandle) return kOfxStatErrBadHandle;
    *propHandle = reinterpret_cast<OfxPropertySetHandle>(&base->props);
    return kOfxStatOK;
}

OfxStatus effectGetParamSet(OfxImageEffectHandle h, OfxParamSetHandle* paramSet) {
    EffectBase* base = asBase(h);
    if (!base || !paramSet) return kOfxStatErrBadHandle;
    *paramSet = reinterpret_cast<OfxParamSetHandle>(h);
    return kOfxStatOK;
}

OfxStatus effectClipDefine(OfxImageEffectHandle h, const char* name,
                            OfxPropertySetHandle* propertySet) {
    EffectBase* base = asBase(h);
    if (!base || base->instance || !name || !propertySet) return kOfxStatErrBadHandle;
    auto* desc = reinterpret_cast<EffectDescriptor*>(base);
    auto clip = std::make_unique<ClipDef>();
    clip->name = name;
    ClipDef* raw = clip.get();
    desc->clips.push_back(std::move(clip));
    *propertySet = reinterpret_cast<OfxPropertySetHandle>(&raw->props);
    return kOfxStatOK;
}

OfxStatus effectClipGetHandle(OfxImageEffectHandle h, const char* name,
                              OfxImageClipHandle* clip, OfxPropertySetHandle* propertySet) {
    EffectBase* base = asBase(h);
    if (!base || !base->instance || !name || !clip) return kOfxStatErrBadHandle;
    auto* inst = reinterpret_cast<EffectInstance*>(base);
    ClipDef* found = inst->findClip(name);
    if (!found) return kOfxStatErrBadHandle;
    *clip = reinterpret_cast<OfxImageClipHandle>(found);
    if (propertySet) *propertySet = reinterpret_cast<OfxPropertySetHandle>(&found->props);
    return kOfxStatOK;
}

OfxStatus effectClipGetPropertySet(OfxImageClipHandle clip, OfxPropertySetHandle* propHandle) {
    ClipDef* c = asClip(clip);
    if (!c || !propHandle) return kOfxStatErrBadHandle;
    *propHandle = reinterpret_cast<OfxPropertySetHandle>(&c->props);
    return kOfxStatOK;
}

OfxStatus effectClipGetImage(OfxImageClipHandle clip, OfxTime,
                             const OfxRectD*,
                             OfxPropertySetHandle* imageHandle) {
    ClipDef* c = asClip(clip);
    if (!c || !c->owner || !imageHandle) return kOfxStatErrBadHandle;
    PropertySet* image = nullptr;
    if (c->name == kOfxImageEffectOutputClipName) {
        image = c->owner->outputImage;
    } else {
        image = c->owner->inputImage;
    }
    if (!image) return kOfxStatFailed;
    *imageHandle = reinterpret_cast<OfxPropertySetHandle>(image);
    return kOfxStatOK;
}

OfxStatus effectClipReleaseImage(OfxPropertySetHandle) {
    // Image property sets are owned by the instance for the duration of the
    // render call; releasing is a no-op.
    return kOfxStatOK;
}

OfxStatus effectClipGetRegionOfDefinition(OfxImageClipHandle clip, OfxTime,
                                          OfxRectD* region) {
    ClipDef* c = asClip(clip);
    if (!c || !c->owner || !region) return kOfxStatErrBadHandle;
    PropertySet* image = nullptr;
    if (c->name == kOfxImageEffectOutputClipName) {
        image = c->owner->outputImage;
    } else {
        image = c->owner->inputImage;
    }
    if (!image) return kOfxStatFailed;
    PropValue* bounds = image->find(kOfxImagePropBounds);
    if (!bounds || bounds->kind != PropKind::Int || bounds->ints.size() < 4) {
        return kOfxStatFailed;
    }
    region->x1 = bounds->ints[0];
    region->y1 = bounds->ints[1];
    region->x2 = bounds->ints[2];
    region->y2 = bounds->ints[3];
    return kOfxStatOK;
}

int effectAbort(OfxImageEffectHandle) { return 0; }

struct HostMemory {
    void* data{nullptr};
};

OfxStatus effectImageMemoryAlloc(OfxImageEffectHandle, size_t nBytes,
                                 OfxImageMemoryHandle* memoryHandle) {
    if (!memoryHandle) return kOfxStatErrBadHandle;
    auto* mem = new HostMemory();
    mem->data = std::calloc(1, nBytes ? nBytes : 1);
    *memoryHandle = reinterpret_cast<OfxImageMemoryHandle>(mem);
    return mem->data ? kOfxStatOK : kOfxStatErrMemory;
}

OfxStatus effectImageMemoryFree(OfxImageMemoryHandle memoryHandle) {
    auto* mem = reinterpret_cast<HostMemory*>(memoryHandle);
    if (!mem) return kOfxStatErrBadHandle;
    std::free(mem->data);
    delete mem;
    return kOfxStatOK;
}

OfxStatus effectImageMemoryLock(OfxImageMemoryHandle memoryHandle, void** returnedPtr) {
    auto* mem = reinterpret_cast<HostMemory*>(memoryHandle);
    if (!mem || !returnedPtr) return kOfxStatErrBadHandle;
    *returnedPtr = mem->data;
    return kOfxStatOK;
}

OfxStatus effectImageMemoryUnlock(OfxImageMemoryHandle) {
    return kOfxStatOK;
}

// ---------------------------------------------------------------------------
// Parameter suite (host side)
// ---------------------------------------------------------------------------

OfxStatus paramDefine(OfxParamSetHandle paramSet, const char* paramType,
                      const char* name, OfxPropertySetHandle* propertySet) {
    EffectBase* base = asBase(paramSet);
    if (!base || base->instance || !paramType || !name || !propertySet) {
        return kOfxStatErrBadHandle;
    }
    auto* desc = reinterpret_cast<EffectDescriptor*>(base);
    auto param = std::make_unique<ParamDef>();
    param->name = name;
    param->type = paramType;
    ParamDef* raw = param.get();
    desc->params.push_back(std::move(param));
    *propertySet = reinterpret_cast<OfxPropertySetHandle>(&raw->props);
    return kOfxStatOK;
}

OfxStatus paramGetHandle(OfxParamSetHandle paramSet, const char* name,
                         OfxParamHandle* param, OfxPropertySetHandle* propertySet) {
    EffectBase* base = asBase(paramSet);
    if (!base || !name || !param) return kOfxStatErrBadHandle;
    ParamDef* found = nullptr;
    if (base->instance) {
        found = reinterpret_cast<EffectInstance*>(base)->findParam(name);
    } else {
        found = reinterpret_cast<EffectDescriptor*>(base)->findParam(name);
    }
    if (!found) return kOfxStatErrBadHandle;
    *param = reinterpret_cast<OfxParamHandle>(found);
    if (propertySet) *propertySet = reinterpret_cast<OfxPropertySetHandle>(&found->props);
    return kOfxStatOK;
}

OfxStatus paramSetGetPropertySet(OfxParamSetHandle paramSet,
                                 OfxPropertySetHandle* propertySet) {
    EffectBase* base = asBase(paramSet);
    if (!base || !propertySet) return kOfxStatErrBadHandle;
    *propertySet = reinterpret_cast<OfxPropertySetHandle>(&base->props);
    return kOfxStatOK;
}

OfxStatus paramGetPropertySet(OfxParamHandle param, OfxPropertySetHandle* propertySet) {
    ParamDef* p = asParam(param);
    if (!p || !propertySet) return kOfxStatErrBadHandle;
    *propertySet = reinterpret_cast<OfxPropertySetHandle>(&p->props);
    return kOfxStatOK;
}

OfxStatus paramGetValue(OfxParamHandle param, ...) {
    ParamDef* p = asParam(param);
    if (!p) return kOfxStatErrBadHandle;
    va_list args;
    va_start(args, param);
    if (p->type == kOfxParamTypeDouble) {
        double* out = va_arg(args, double*);
        if (out) *out = p->dbl;
    } else if (p->type == kOfxParamTypeInteger) {
        int* out = va_arg(args, int*);
        if (out) *out = p->integer;
    } else if (p->type == kOfxParamTypeBoolean) {
        int* out = va_arg(args, int*);
        if (out) *out = p->boolean ? 1 : 0;
    } else if (p->type == kOfxParamTypeString) {
        char** out = va_arg(args, char**);
        if (out) *out = const_cast<char*>(p->text.c_str());
    }
    va_end(args);
    return kOfxStatOK;
}

OfxStatus paramGetValueAtTime(OfxParamHandle param, OfxTime time, ...) {
    (void)time;
    ParamDef* p = asParam(param);
    if (!p) return kOfxStatErrBadHandle;
    va_list args;
    va_start(args, time);
    if (p->type == kOfxParamTypeDouble) {
        double* out = va_arg(args, double*);
        if (out) *out = p->dbl;
    } else if (p->type == kOfxParamTypeInteger) {
        int* out = va_arg(args, int*);
        if (out) *out = p->integer;
    } else if (p->type == kOfxParamTypeBoolean) {
        int* out = va_arg(args, int*);
        if (out) *out = p->boolean ? 1 : 0;
    } else if (p->type == kOfxParamTypeString) {
        char** out = va_arg(args, char**);
        if (out) *out = const_cast<char*>(p->text.c_str());
    }
    va_end(args);
    return kOfxStatOK;
}

OfxStatus paramGetDerivative(OfxParamHandle, OfxTime, ...) { return kOfxStatErrUnsupported; }
OfxStatus paramGetIntegral(OfxParamHandle, OfxTime, OfxTime, ...) { return kOfxStatErrUnsupported; }

OfxStatus paramSetValue(OfxParamHandle param, ...) {
    ParamDef* p = asParam(param);
    if (!p) return kOfxStatErrBadHandle;
    va_list args;
    va_start(args, param);
    if (p->type == kOfxParamTypeDouble) {
        p->dbl = va_arg(args, double);
    } else if (p->type == kOfxParamTypeInteger) {
        p->integer = va_arg(args, int);
    } else if (p->type == kOfxParamTypeBoolean) {
        p->boolean = va_arg(args, int) != 0;
    } else if (p->type == kOfxParamTypeString) {
        const char* text = va_arg(args, const char*);
        p->text = text ? text : "";
    }
    va_end(args);
    return kOfxStatOK;
}

OfxStatus paramSetValueAtTime(OfxParamHandle param, OfxTime time, ...) {
    (void)time;
    ParamDef* p = asParam(param);
    if (!p) return kOfxStatErrBadHandle;
    va_list args;
    va_start(args, time);
    if (p->type == kOfxParamTypeDouble) {
        p->dbl = va_arg(args, double);
    } else if (p->type == kOfxParamTypeInteger) {
        p->integer = va_arg(args, int);
    } else if (p->type == kOfxParamTypeBoolean) {
        p->boolean = va_arg(args, int) != 0;
    } else if (p->type == kOfxParamTypeString) {
        const char* text = va_arg(args, const char*);
        p->text = text ? text : "";
    }
    va_end(args);
    return kOfxStatOK;
}

OfxStatus paramGetNumKeys(OfxParamHandle, unsigned int* number) {
    if (number) *number = 0;
    return kOfxStatOK;
}
OfxStatus paramGetKeyTime(OfxParamHandle, unsigned int, OfxTime*) { return kOfxStatErrUnsupported; }
OfxStatus paramGetKeyIndex(OfxParamHandle, OfxTime, int, int*) { return kOfxStatErrUnsupported; }
OfxStatus paramDeleteKey(OfxParamHandle, OfxTime) { return kOfxStatOK; }
OfxStatus paramDeleteAllKeys(OfxParamHandle) { return kOfxStatOK; }
OfxStatus paramCopy(OfxParamHandle, OfxParamHandle, OfxTime, const OfxRangeD*) { return kOfxStatErrUnsupported; }
OfxStatus paramEditBegin(OfxParamSetHandle, const char*) { return kOfxStatOK; }
OfxStatus paramEditEnd(OfxParamSetHandle) { return kOfxStatOK; }

// ---------------------------------------------------------------------------
// Host + suite registry
// ---------------------------------------------------------------------------

struct HostSuites {
    OfxHost host{};
    OfxPropertySuiteV1 prop{};
    OfxImageEffectSuiteV1 effect{};
    OfxParameterSuiteV1 param{};

    HostSuites() {
        prop.propSetPointer = propSetPointer;
        prop.propSetString = propSetString;
        prop.propSetDouble = propSetDouble;
        prop.propSetInt = propSetInt;
        prop.propSetPointerN = propSetPointerN;
        prop.propSetStringN = propSetStringN;
        prop.propSetDoubleN = propSetDoubleN;
        prop.propSetIntN = propSetIntN;
        prop.propGetPointer = propGetPointer;
        prop.propGetString = propGetString;
        prop.propGetDouble = propGetDouble;
        prop.propGetInt = propGetInt;
        prop.propGetPointerN = propGetPointerN;
        prop.propGetStringN = propGetStringN;
        prop.propGetDoubleN = propGetDoubleN;
        prop.propGetIntN = propGetIntN;
        prop.propReset = propReset;
        prop.propGetDimension = propGetDimension;

        effect.getPropertySet = effectGetPropertySet;
        effect.getParamSet = effectGetParamSet;
        effect.clipDefine = effectClipDefine;
        effect.clipGetHandle = effectClipGetHandle;
        effect.clipGetPropertySet = effectClipGetPropertySet;
        effect.clipGetImage = effectClipGetImage;
        effect.clipReleaseImage = effectClipReleaseImage;
        effect.clipGetRegionOfDefinition = effectClipGetRegionOfDefinition;
        effect.abort = effectAbort;
        effect.imageMemoryAlloc = effectImageMemoryAlloc;
        effect.imageMemoryFree = effectImageMemoryFree;
        effect.imageMemoryLock = effectImageMemoryLock;
        effect.imageMemoryUnlock = effectImageMemoryUnlock;

        param.paramDefine = paramDefine;
        param.paramGetHandle = paramGetHandle;
        param.paramSetGetPropertySet = paramSetGetPropertySet;
        param.paramGetPropertySet = paramGetPropertySet;
        param.paramGetValue = paramGetValue;
        param.paramGetValueAtTime = paramGetValueAtTime;
        param.paramGetDerivative = paramGetDerivative;
        param.paramGetIntegral = paramGetIntegral;
        param.paramSetValue = paramSetValue;
        param.paramSetValueAtTime = paramSetValueAtTime;
        param.paramGetNumKeys = paramGetNumKeys;
        param.paramGetKeyTime = paramGetKeyTime;
        param.paramGetKeyIndex = paramGetKeyIndex;
        param.paramDeleteKey = paramDeleteKey;
        param.paramDeleteAllKeys = paramDeleteAllKeys;
        param.paramCopy = paramCopy;
        param.paramEditBegin = paramEditBegin;
        param.paramEditEnd = paramEditEnd;

        host.host = reinterpret_cast<OfxPropertySetHandle>(this);
        host.fetchSuite = &fetchSuite;
    }

    static const void* fetchSuite(OfxPropertySetHandle hostHandle,
                                  const char* suiteName, int suiteVersion) {
        auto* self = reinterpret_cast<HostSuites*>(hostHandle);
        if (!self || suiteVersion != 1 || !suiteName) return nullptr;
        if (std::strcmp(suiteName, kOfxPropertySuite) == 0) return &self->prop;
        if (std::strcmp(suiteName, kOfxImageEffectSuite) == 0) return &self->effect;
        if (std::strcmp(suiteName, kOfxParameterSuite) == 0) return &self->param;
        return nullptr;
    }
};

HostSuites& hostSuites() {
    static HostSuites suites;
    return suites;
}

// ---------------------------------------------------------------------------
// Plugin wrapper
// ---------------------------------------------------------------------------

struct LoadedPlugin {
    void* dl{nullptr};
    const OfxPlugin* ofxPlugin{nullptr};
    std::string id;
    std::string label;
    std::string grouping;
    std::mutex mutex;
    std::unique_ptr<EffectDescriptor> desc;
};

std::string sanitizeId(const std::string& raw) {
    std::string out;
    out.reserve(raw.size());
    for (char c : raw) {
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
            (c >= '0' && c <= '9') || c == '.' || c == '_' || c == '-') {
            out.push_back(c);
        } else {
            out.push_back('_');
        }
    }
    return out;
}

std::string propString(const PropertySet& props, const char* name, int index = 0) {
    const PropValue* p = props.find(name);
    if (!p || p->kind != PropKind::String ||
        static_cast<size_t>(index) >= p->strings.size()) {
        return {};
    }
    return p->strings[index];
}

bool propContains(const PropertySet& props, const char* name, const std::string& needle) {
    const PropValue* p = props.find(name);
    if (!p || p->kind != PropKind::String) return false;
    for (const auto& s : p->strings) {
        if (s == needle) return true;
    }
    return false;
}

void copyProps(PropertySet& dst, const PropertySet& src) { dst = src; }

EffectInstance* createInstance(LoadedPlugin& plugin) {
    auto inst = std::make_unique<EffectInstance>();
    copyProps(inst->props, plugin.desc->props);
    inst->props.setString(kOfxImageEffectPropContext, 0, kOfxImageEffectContextFilter);

    for (const auto& p : plugin.desc->params) {
        auto copy = std::make_unique<ParamDef>();
        copy->name = p->name;
        copy->type = p->type;
        copyProps(copy->props, p->props);
        copy->dbl = p->dbl;
        copy->integer = p->integer;
        copy->boolean = p->boolean;
        copy->text = p->text;
        inst->params.push_back(std::move(copy));
    }
    for (const auto& c : plugin.desc->clips) {
        auto copy = std::make_unique<ClipDef>();
        copy->name = c->name;
        copyProps(copy->props, c->props);
        copy->owner = inst.get();
        inst->clips.push_back(std::move(copy));
    }

    const OfxStatus status = plugin.ofxPlugin->mainEntry(
        kOfxActionCreateInstance, reinterpret_cast<const void*>(inst.get()), nullptr,
        nullptr);
    if (status != kOfxStatOK && status != kOfxStatReplyDefault) {
        return nullptr;
    }
    return inst.release();
}

void destroyInstance(LoadedPlugin& plugin, EffectInstance* inst) {
    if (!inst) return;
    plugin.ofxPlugin->mainEntry(kOfxActionDestroyInstance,
                               reinterpret_cast<const void*>(inst), nullptr,
                               nullptr);
    delete inst;
}

class OpenFXEffect : public IEffect {
public:
    explicit OpenFXEffect(std::shared_ptr<LoadedPlugin> plugin)
        : plugin_(std::move(plugin)) {}

    std::string_view name() const override { return plugin_->id; }

    std::string_view displayName() const override {
        return plugin_->label.empty() ? plugin_->id : plugin_->label;
    }

    std::vector<ParamSpec> paramSpecs() const override {
        auto numberProp = [](const PropertySet& props, const char* name,
                             double fallback, bool* found) {
            const PropValue* p = props.find(name);
            *found = false;
            if (!p) return fallback;
            if (p->kind == PropKind::Double && !p->doubles.empty()) {
                *found = true;
                return p->doubles[0];
            }
            if (p->kind == PropKind::Int && !p->ints.empty()) {
                *found = true;
                return static_cast<double>(p->ints[0]);
            }
            return fallback;
        };

        std::vector<ParamSpec> specs;
        for (const auto& p : plugin_->desc->params) {
            if (p->type != kOfxParamTypeDouble &&
                p->type != kOfxParamTypeInteger &&
                p->type != kOfxParamTypeBoolean) {
                continue;
            }
            ParamSpec spec;
            spec.key = p->name;
            spec.label = propString(p->props, kOfxPropLabel);
            if (spec.label.empty()) spec.label = p->name;
            spec.min = 0.0;
            spec.max = 1.0;
            spec.def = p->dbl;
            if (p->type == kOfxParamTypeInteger) {
                // Integer params default to a sane 0..100 range only when the
                // plugin does not declare its own bounds.
                bool found = false;
                spec.min = numberProp(p->props, kOfxParamPropMin, 0.0, &found);
                if (!found) {
                    spec.min = numberProp(p->props, kOfxParamPropDisplayMin, 0.0, &found);
                }
                spec.max = numberProp(p->props, kOfxParamPropMax, 100.0, &found);
                if (!found) {
                    spec.max = numberProp(p->props, kOfxParamPropDisplayMax, 100.0, &found);
                }
                spec.def = static_cast<double>(p->integer);
            } else if (p->type == kOfxParamTypeBoolean) {
                spec.min = 0.0;
                spec.max = 1.0;
                spec.def = p->boolean ? 1.0 : 0.0;
            } else {
                bool found = false;
                spec.min = numberProp(p->props, kOfxParamPropMin, 0.0, &found);
                if (!found) {
                    spec.min = numberProp(p->props, kOfxParamPropDisplayMin, 0.0, &found);
                }
                spec.max = numberProp(p->props, kOfxParamPropMax, 1.0, &found);
                if (!found) {
                    spec.max = numberProp(p->props, kOfxParamPropDisplayMax, 1.0, &found);
                }
                spec.def = numberProp(p->props, kOfxParamPropDefault, spec.def, &found);
            }
            specs.push_back(spec);
        }
        return specs;
    }

    void apply(std::vector<uint8_t>& data, uint32_t width, uint32_t height,
               uint32_t linesize, const nlohmann::json& params) override {
        if (!plugin_ || width == 0 || height == 0 || !plugin_->ofxPlugin) return;
        if (linesize < width * 4) return;

        std::lock_guard<std::mutex> lock(plugin_->mutex);

        // BGRA (possibly padded rows) -> contiguous RGBA for OFX.
        std::vector<uint8_t> rgba(static_cast<size_t>(width) * height * 4);
        for (uint32_t y = 0; y < height; ++y) {
            const uint8_t* src = data.data() + static_cast<size_t>(y) * linesize;
            uint8_t* dst = rgba.data() + static_cast<size_t>(y) * width * 4;
            for (uint32_t x = 0; x < width; ++x) {
                dst[x * 4 + 0] = src[x * 4 + 2]; // R
                dst[x * 4 + 1] = src[x * 4 + 1]; // G
                dst[x * 4 + 2] = src[x * 4 + 0]; // B
                dst[x * 4 + 3] = src[x * 4 + 3]; // A
            }
        }

        EffectInstance* inst = createInstance(*plugin_);
        if (!inst) return;

        for (auto& p : inst->params) {
            if (!params.is_object() || !params.contains(p->name)) continue;
            const auto& value = params[p->name];
            if (p->type == kOfxParamTypeDouble && value.is_number()) {
                p->dbl = value.get<double>();
            } else if (p->type == kOfxParamTypeInteger && value.is_number()) {
                p->integer = static_cast<int>(value.get<double>());
            } else if (p->type == kOfxParamTypeBoolean) {
                p->boolean = value.is_boolean() ? value.get<bool>()
                                                : (value.is_number() && value.get<double>() != 0.0);
            }
        }

        std::vector<uint8_t> output(static_cast<size_t>(width) * height * 4, 0);

        PropertySet inputImage;
        inputImage.setPointer(kOfxImagePropData, 0, rgba.data());
        int bounds[4] = {0, 0, static_cast<int>(width), static_cast<int>(height)};
        inputImage.setInts(kOfxImagePropBounds, bounds, 4);
        inputImage.setInts(kOfxImagePropRegionOfDefinition, bounds, 4);
        inputImage.setInt(kOfxImagePropRowBytes, 0, static_cast<int>(width * 4));
        inputImage.setString(kOfxImageEffectPropComponents, 0, kOfxImageComponentRGBA);
        inputImage.setString(kOfxImageEffectPropPixelDepth, 0, kOfxBitDepthByte);

        PropertySet outputImage = inputImage;
        outputImage.setPointer(kOfxImagePropData, 0, output.data());

        inst->inputImage = &inputImage;
        inst->outputImage = &outputImage;

        PropertySet inArgs;
        inArgs.setDouble(kOfxPropTime, 0, 0.0);
        inArgs.setInts(kOfxImageEffectPropRenderWindow, bounds, 4);
        double scale[2] = {1.0, 1.0};
        inArgs.setDoubles(kOfxImageEffectPropRenderScale, scale, 2);
        double projectSize[2] = {static_cast<double>(width), static_cast<double>(height)};
        inArgs.setDoubles(kOfxImageEffectPropProjectSize, projectSize, 2);
        inArgs.setDoubles(kOfxImageEffectPropProjectExtent, projectSize, 2);
        double projectOffset[2] = {0.0, 0.0};
        inArgs.setDoubles(kOfxImageEffectPropProjectOffset, projectOffset, 2);
        inArgs.setDouble(kOfxImageEffectPropProjectPixelAspectRatio, 0, 1.0);
        inArgs.setInt(kOfxImageEffectPropRenderQualityDraft, 0, 0);
        const double frameRange[2] = {0.0, 0.0};
        inArgs.setDoubles(kOfxImageEffectPropFrameRange, frameRange, 2);
        inArgs.setDouble(kOfxImageEffectPropFrameStep, 0, 1.0);
        double frameRate = 24.0;
        inArgs.setDouble(kOfxImageEffectPropFrameRate, 0, frameRate);

        const OfxStatus status = plugin_->ofxPlugin->mainEntry(
            kOfxImageEffectActionRender, reinterpret_cast<const void*>(inst),
            reinterpret_cast<OfxPropertySetHandle>(&inArgs), nullptr);

        inst->inputImage = nullptr;
        inst->outputImage = nullptr;
        destroyInstance(*plugin_, inst);

        if (status != kOfxStatOK && status != kOfxStatReplyDefault) return;

        // RGBA -> BGRA into the caller's frame.
        for (uint32_t y = 0; y < height; ++y) {
            const uint8_t* src = output.data() + static_cast<size_t>(y) * width * 4;
            uint8_t* dst = data.data() + static_cast<size_t>(y) * linesize;
            for (uint32_t x = 0; x < width; ++x) {
                dst[x * 4 + 0] = src[x * 4 + 2];
                dst[x * 4 + 1] = src[x * 4 + 1];
                dst[x * 4 + 2] = src[x * 4 + 0];
                dst[x * 4 + 3] = src[x * 4 + 3];
            }
        }
    }

private:
    std::shared_ptr<LoadedPlugin> plugin_;
};

// ---------------------------------------------------------------------------
// Discovery
// ---------------------------------------------------------------------------

std::vector<std::string> defaultSearchPaths() {
    std::vector<std::string> dirs;
    auto splitEnv = [&dirs](const char* env) {
        if (!env || !*env) return;
        std::string value(env);
        size_t start = 0;
        while (start <= value.size()) {
            size_t end = value.find(':', start);
            if (end == std::string::npos) end = value.size();
            if (end > start) dirs.push_back(value.substr(start, end - start));
            start = end + 1;
        }
    };
    splitEnv(std::getenv("BL_OPENFX_PATH"));
    splitEnv(std::getenv("OFX_PLUGIN_PATH"));

    const char* home = std::getenv("HOME");
    if (home && *home) {
        dirs.push_back(std::string(home) + "/.local/share/bucharest-lite/openfx");
        dirs.push_back(std::string(home) + "/.openfx");
    }
    dirs.push_back("/usr/local/lib/openfx");
    dirs.push_back("/usr/lib/openfx");
    dirs.push_back("/usr/lib64/openfx");
    return dirs;
}

bool isRegularFile(const std::string& path) {
    struct stat st {};
    if (::stat(path.c_str(), &st) != 0) return false;
    return S_ISREG(st.st_mode);
}

bool isDirectory(const std::string& path) {
    struct stat st {};
    if (::stat(path.c_str(), &st) != 0) return false;
    return S_ISDIR(st.st_mode);
}

void collectCandidates(const std::string& dir, std::vector<std::string>& out,
                       int depth) {
    if (depth > 4) return;
    DIR* d = ::opendir(dir.c_str());
    if (!d) return;
    struct dirent* entry = nullptr;
    while ((entry = ::readdir(d)) != nullptr) {
        const std::string name = entry->d_name;
        if (name == "." || name == "..") continue;
        const std::string full = dir + "/" + name;
        const bool hasSo = name.size() > 3 &&
                           name.compare(name.size() - 3, 3, ".so") == 0;
        const bool hasOfx = name.size() > 4 &&
                            name.compare(name.size() - 4, 4, ".ofx") == 0;
        const bool isBundle = name.size() > 11 &&
                              name.compare(name.size() - 11, 11, ".ofx.bundle") == 0;
        if (isBundle || isDirectory(full)) {
            collectCandidates(full, out, depth + 1);
        } else if ((hasSo || hasOfx) && isRegularFile(full)) {
            out.push_back(full);
        }
    }
    ::closedir(d);
}

using GetNumberOfPluginsFn = int (*)();
using GetPluginFn = OfxPlugin* (*)(int);
using SetHostFn = OfxStatus (*)(const OfxHost*);

void loadBinary(const std::string& path, EffectRegistry& registry) {
    void* dl = ::dlopen(path.c_str(), RTLD_NOW | RTLD_LOCAL);
    if (!dl) return;

    auto getCount = reinterpret_cast<GetNumberOfPluginsFn>(
        ::dlsym(dl, "OfxGetNumberOfPlugins"));
    auto getPlugin = reinterpret_cast<GetPluginFn>(::dlsym(dl, "OfxGetPlugin"));
    if (!getCount || !getPlugin) {
        ::dlclose(dl);
        return;
    }

    auto setHost = reinterpret_cast<SetHostFn>(::dlsym(dl, "OfxSetHost"));
    if (setHost) {
        setHost(&hostSuites().host);
    }

    const int count = getCount();
    if (count <= 0) {
        ::dlclose(dl);
        return;
    }

    bool anyRegistered = false;
    for (int i = 0; i < count; ++i) {
        const OfxPlugin* plugin = getPlugin(i);
        if (!plugin || !plugin->mainEntry) continue;

        if (!setHost && plugin->setHost) {
            plugin->setHost(&hostSuites().host);
        }

        const OfxStatus loadStatus =
            plugin->mainEntry(kOfxActionLoad, nullptr, nullptr, nullptr);
        if (loadStatus != kOfxStatOK && loadStatus != kOfxStatReplyDefault) {
            continue;
        }

        auto desc = std::make_unique<EffectDescriptor>();
        const OfxStatus describeStatus =
            plugin->mainEntry(kOfxActionDescribe, reinterpret_cast<const void*>(desc.get()), nullptr, nullptr);
        if (describeStatus != kOfxStatOK && describeStatus != kOfxStatReplyDefault) {
            plugin->mainEntry(kOfxActionUnload, nullptr, nullptr, nullptr);
            continue;
        }

        PropertySet contextArgs;
        contextArgs.setString(kOfxImageEffectPropContext, 0,
                              kOfxImageEffectContextFilter);
        const OfxStatus contextStatus = plugin->mainEntry(
            kOfxImageEffectActionDescribeInContext,
            reinterpret_cast<const void*>(desc.get()),
            reinterpret_cast<OfxPropertySetHandle>(&contextArgs), nullptr);
        if (contextStatus != kOfxStatOK && contextStatus != kOfxStatReplyDefault) {
            plugin->mainEntry(kOfxActionUnload, nullptr, nullptr, nullptr);
            continue;
        }

        if (!propContains(desc->props, kOfxImageEffectPropSupportedContexts,
                          kOfxImageEffectContextFilter)) {
            plugin->mainEntry(kOfxActionUnload, nullptr, nullptr, nullptr);
            continue;
        }
        if (!propContains(desc->props, kOfxImageEffectPropSupportedPixelDepths,
                          kOfxBitDepthByte)) {
            // Missing list means "no restriction"; keep the plugin if absent.
            const PropValue* depths =
                desc->props.find(kOfxImageEffectPropSupportedPixelDepths);
            if (depths) {
                plugin->mainEntry(kOfxActionUnload, nullptr, nullptr, nullptr);
                continue;
            }
        }

        auto loaded = std::make_shared<LoadedPlugin>();
        loaded->dl = dl;
        loaded->ofxPlugin = plugin;
        loaded->label = propString(desc->props, kOfxPropLabel);
        if (loaded->label.empty()) loaded->label = propString(desc->props, kOfxPropName);
        if (loaded->label.empty() && plugin->pluginIdentifier) {
            loaded->label = plugin->pluginIdentifier;
        }

        const std::string identifier =
            plugin->pluginIdentifier ? plugin->pluginIdentifier : loaded->label;
        loaded->id = std::string(kOpenFXPrefix) + sanitizeId(identifier);
        if (loaded->id == kOpenFXPrefix || loaded->id.size() <= std::strlen(kOpenFXPrefix)) {
            loaded->id = std::string(kOpenFXPrefix) + "plugin_" + std::to_string(i);
        }

        for (const auto& p : desc->params) {
            if (p->type == kOfxParamTypeDouble) {
                const PropValue* def = p->props.find(kOfxParamPropDefault);
                if (def && def->kind == PropKind::Double && !def->doubles.empty()) {
                    p->dbl = def->doubles[0];
                }
            } else if (p->type == kOfxParamTypeInteger) {
                const PropValue* def = p->props.find(kOfxParamPropDefault);
                if (def && def->kind == PropKind::Int && !def->ints.empty()) {
                    p->integer = def->ints[0];
                }
            } else if (p->type == kOfxParamTypeBoolean) {
                const PropValue* def = p->props.find(kOfxParamPropDefault);
                if (def && def->kind == PropKind::Int && !def->ints.empty()) {
                    p->boolean = def->ints[0] != 0;
                }
            }
        }
        loaded->desc = std::move(desc);

        if (registry.find(loaded->id)) {
            plugin->mainEntry(kOfxActionUnload, nullptr, nullptr, nullptr);
            continue;
        }

        registry.registerEffect(std::make_unique<OpenFXEffect>(loaded));
        anyRegistered = true;
    }

    if (!anyRegistered) {
        // Keep the library open only if at least one effect references it;
        // otherwise unload to avoid leaking handles.
        ::dlclose(dl);
    }
}

} // namespace

void loadOpenFXEffectsFromDirectory(const std::string& dir) {
    if (dir.empty()) return;
    EffectRegistry& registry = EffectRegistry::instance();
    std::vector<std::string> candidates;
    collectCandidates(dir, candidates, 0);
    for (const std::string& path : candidates) {
        loadBinary(path, registry);
    }
}

void loadOpenFXEffects() {
    for (const std::string& dir : defaultSearchPaths()) {
        loadOpenFXEffectsFromDirectory(dir);
    }
}

size_t openFXEffectCount() {
    size_t count = 0;
    for (const std::string& id : EffectRegistry::instance().catalog()) {
        if (id.rfind(kOpenFXPrefix, 0) == 0) ++count;
    }
    return count;
}

#else

void loadOpenFXEffects() {}

void loadOpenFXEffectsFromDirectory(const std::string&) {}

size_t openFXEffectCount() { return 0; }

#endif // BL_BUILD_OPENFX

} // namespace bl
