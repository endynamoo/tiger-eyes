// SPDX-License-Identifier: GPL-2.0-or-later
#include "Headset.h"

#include <cstdio>
#include <vector>

#include "RunLog.h"
#include "Win.h"
#include "name.h"

#ifdef OWN_OPENXR  // CMake: -DOPENXR_INCLUDE=<a folder with openxr/openxr.h>, as native/build-win.ps1 takes it
#define XR_NO_PROTOTYPES
#include <openxr/openxr.h>
#endif

namespace app::headset {

using checks::Answer;

Seen Read(const std::string& text) {
    const runlog::Record r = runlog::Parse(text);
    Seen seen;
    const std::string a = r.Get("answer");
    seen.answer = a == "found" ? Answer::Found : a == "no-headset" ? Answer::NoHeadset : a == "no-runtime" ? Answer::NoRuntime : a == "no-loader" ? Answer::NoLoader : Answer::Silent;
    seen.name = win::Wide(r.Get("headset")), seen.software = win::Wide(r.Get("software"));
    sscanf_s(r.Get("eye").c_str(), "%dx%d", &seen.width, &seen.height);
    return seen;
}

Seen Ask(const std::wstring& loader, DWORD ms, HANDLE stop) {
    const win::Said said = win::Ask({win::Utf8(win::ExePath()), "--headset", win::Utf8(loader)}, win::Environment(), win::ExeDir(), ms, stop);
    Seen seen = Read(said.text);
    static constexpr const char* kWords[] = {"not asked", "asking", "did not answer", "no runtime", "no headset", "no loader", "found"};
    win::Log("headset: %s%s%s", kWords[static_cast<int>(seen.answer)], seen.software.empty() ? "" : ", ", win::Utf8(seen.software).c_str());
    return seen;
}

int Child(const std::wstring& loader) {
    win::OpenOutput();
    runlog::Record out;
    const auto say = [&](const char* answer) {
        out.Set("answer", answer);
        win::Print(win::Wide(out.Text()));
        return 0;
    };
#ifndef OWN_OPENXR
    (void)loader;
    return say("no-loader");  // built without the OpenXR headers
#else
    HMODULE lib = LoadLibraryExW(loader.c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
    const auto get = lib ? reinterpret_cast<PFN_xrGetInstanceProcAddr>(GetProcAddress(lib, "xrGetInstanceProcAddr")) : nullptr;
    if (!get) return say("no-loader");
    XrInstance instance = XR_NULL_HANDLE;
    const auto find = [&](const char* name, auto* to) { return XR_SUCCEEDED(get(instance, name, reinterpret_cast<PFN_xrVoidFunction*>(to))) && *to; };
    PFN_xrCreateInstance create = nullptr;
    if (!find("xrCreateInstance", &create)) return say("no-loader");
    XrInstanceCreateInfo info{XR_TYPE_INSTANCE_CREATE_INFO};
    std::snprintf(info.applicationInfo.applicationName, XR_MAX_APPLICATION_NAME_SIZE, "%s launcher", OWN_NAME);
    info.applicationInfo.applicationVersion = 1;
    info.applicationInfo.apiVersion = XR_MAKE_VERSION(1, 0, 0);
    if (XR_FAILED(create(&info, &instance))) return say("no-runtime");
    PFN_xrGetInstanceProperties properties = nullptr;
    PFN_xrGetSystem system = nullptr;
    PFN_xrGetSystemProperties systemProperties = nullptr;
    PFN_xrEnumerateViewConfigurationViews views = nullptr;
    PFN_xrDestroyInstance destroy = nullptr;
    XrInstanceProperties p{XR_TYPE_INSTANCE_PROPERTIES};
    if (find("xrGetInstanceProperties", &properties) && XR_SUCCEEDED(properties(instance, &p))) {
        out.Set("software", std::string(p.runtimeName) + " " + std::to_string(XR_VERSION_MAJOR(p.runtimeVersion)) + "." + std::to_string(XR_VERSION_MINOR(p.runtimeVersion)) + "." +
                                std::to_string(XR_VERSION_PATCH(p.runtimeVersion)));
    }
    XrSystemGetInfo wanted{XR_TYPE_SYSTEM_GET_INFO};
    wanted.formFactor = XR_FORM_FACTOR_HEAD_MOUNTED_DISPLAY;
    XrSystemId id = XR_NULL_SYSTEM_ID;
    const bool there = find("xrGetSystem", &system) && XR_SUCCEEDED(system(instance, &wanted, &id));
    if (there) {
        XrSystemProperties s{XR_TYPE_SYSTEM_PROPERTIES};
        if (find("xrGetSystemProperties", &systemProperties) && XR_SUCCEEDED(systemProperties(instance, id, &s))) out.Set("headset", s.systemName);
        uint32_t count = 0;
        if (find("xrEnumerateViewConfigurationViews", &views) && XR_SUCCEEDED(views(instance, id, XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO, 0, &count, nullptr)) && count) {
            std::vector<XrViewConfigurationView> eyes(count, {XR_TYPE_VIEW_CONFIGURATION_VIEW});
            if (XR_SUCCEEDED(views(instance, id, XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO, count, &count, eyes.data())))
                out.Set("eye", std::to_string(eyes[0].recommendedImageRectWidth) + "x" + std::to_string(eyes[0].recommendedImageRectHeight));
        }
    }
    say(there ? "found" : "no-headset");  // before the runtime is taken down: that may hang as well
    if (find("xrDestroyInstance", &destroy)) destroy(instance);
    return 0;
#endif
}

}  // namespace app::headset
