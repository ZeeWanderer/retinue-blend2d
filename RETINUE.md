# Retinue host executor

This branch follows [Blend2D master](https://github.com/blend2d/blend2d/tree/master).
The normal context API still uses Blend2D's own workers. The opt-in
[extension](blend2d/retinue_executor.h) lets a host dispatch geometry jobs
and raster bands on its own pool. This does not establish a frame-time gain.

The executor receives one callback per batch, including implicit flushes.
Run every logical lane once for geometry preparation (if present), join,
then run every paint lane once and join before returning. Fixed blit and
mask storage must stay valid from submission; the host may populate those
pixels until the preparation join, even for batches without geometry.
Lane zero runs on the caller. Lanes may run serially and need not
keep the same OS thread across phases. The host must outlive all contexts
that borrow it; callbacks must not throw or reenter that context. The join
must publish writes to the next phase, including edges stored in lane scratch.

For dense batches with more than two bands per lane, hosted paint lanes
start at their lane index and claim subsequent bands from a shared cursor.
Each lane reserves the next band before it consumes the current one. This
keeps its edge state moving forward even when the lanes run serially.
Short or sparse batches and native workers keep a fixed stride. The host
does not schedule individual bands.

With an AsmJit source checkout:

```sh
cmake -S . -B build/host -DBLEND2D_STATIC=ON -DBLEND2D_RETINUE_TEST=ON \
  -DASMJIT_DIR=/absolute/path/to/asmjit -DCMAKE_BUILD_TYPE=Release
cmake --build build/host --target bl_retinue_worker_contract
ctest --test-dir build/host -R retinue_worker_contract --output-on-failure
```

The test varies logical lanes and host participants independently, checks
empty batches and deferred source reads, and compares pixels across sparse
and dense flushes, clipped paths crossing many bands and context end.
Keep the executor patches linear on top of upstream master. When updating
the base, compare the patch series with `git range-diff` and run the worker
contract. Publish the tested fork revision before updating Retinue's pin.
