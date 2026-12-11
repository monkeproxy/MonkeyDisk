#pragma once

#include "core/io_engine/io_engine.h"

namespace md::modes {

// Safe (Read-Only) modes
void run_sequential_read(IoRunContext& ctx, int passes);
void run_random_read_ftl(IoRunContext& ctx);
void run_safe_mixed_temp_file(IoRunContext& ctx);

// Destructive Bench modes (always double-checked by SafetyGuard inside!)
void run_full_bench_cycle(IoRunContext& ctx);
void run_slc_transition_write(IoRunContext& ctx);

} // namespace md::modes
