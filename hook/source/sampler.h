// SPDX-License-Identifier: GPL-2.0-only
// kaiHEN's attach module's core sampler (sampler.c) and frame counter (fps.c) as of
// 94ad64a5, which DockPerf's module carries. kaiHEN 1.0.0's own module no longer has them.
#pragma once

/// Starts the core sampler's thread and publishes kaihenCpuLoad (sampler.c).
void kaihenStartCpuSampler(void);
