// Retinue experiment. SPDX-License-Identifier: Zlib
#ifndef BLEND2D_RETINUE_EXECUTOR_H_INCLUDED
#define BLEND2D_RETINUE_EXECUTOR_H_INCLUDED

#include <blend2d/blend2d.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef void (BL_CDECL *BLRetinueLane)(void* batch, uint32_t lane);
typedef struct BLRetinueExecutor {
  void* user;
  // Run every lane exactly once, lane 0 on the caller. Join before returning.
  // Lanes may run serially. Neither callback may throw or reenter the context.
  void (BL_CDECL *run)(void* user, uint32_t lanes, BLRetinueLane body, void* batch);
} BLRetinueExecutor;

// Copies the callbacks; user must outlive the context. thread_count includes the caller.
BL_API BLResult BL_CDECL bl_retinue_context_begin(BLContextCore* ctx, BLImageCore* image,
  const BLContextCreateInfo* options, const BLRetinueExecutor* executor) BL_NOEXCEPT_C;

#ifdef __cplusplus
}
#endif
#endif
