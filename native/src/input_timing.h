// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <stdint.h>

// Pre-present timing passed from VideoOut to Vulkan for capped present pacing.
typedef struct {
    uint64_t gnm_ns, video_ns;
    int backlog;
    unsigned tag;         // D1_VR=2: the eye and pair this picture is (d1vr.h), else 0
} D1PresentTiming;
