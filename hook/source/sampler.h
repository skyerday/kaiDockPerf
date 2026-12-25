// SPDX-License-Identifier: GPL-2.0-only
// kaiHEN's attach module's core sampler (sampler.c) and frame counter (third_party/kaihen's fps.c),
// which DockPerf's module carries since it replaces that module.
#pragma once

/// Starts the core sampler's thread and publishes kaihenCpuLoad (sampler.c).
void kaihenStartCpuSampler(void);
