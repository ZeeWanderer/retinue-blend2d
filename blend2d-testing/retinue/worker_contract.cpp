// SPDX-License-Identifier: Zlib
// Differential test for the fork's phase executor. Not a frame-time benchmark.
#include <blend2d/retinue_executor.h>
#include <barrier>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <thread>

static void require(bool ok, const char* what) {
  if (!ok) { std::fprintf(stderr, "%s\n", what); std::abort(); }
}

class Host {
  unsigned width;
  std::barrier<> start, finish;
  std::jthread workers[3];
  BLRetinueLane lane{};
  void* data{};
  unsigned lanes{};
  bool stopping{};

  void work(unsigned id) {
    // Reverse order on each helper to avoid relying on the native launch order.
    for (unsigned i = id; i < lanes; i += width)
      lane(data, i == 0 ? 0 : lanes - i);
  }
  void phase(BLRetinueLane body) {
    ++phases;
    lane = body;
    start.arrive_and_wait();
    work(0);
    finish.arrive_and_wait();
  }
public:
  unsigned batches = 0, phases = 0;
  uint32_t* pending_pixel{};
  explicit Host(unsigned n) : width(n), start(n), finish(n) {
    for (unsigned i = 1; i < width; ++i)
      workers[i - 1] = std::jthread([this, i] {
        for (;;) {
          start.arrive_and_wait();
          if (stopping) return;
          work(i);
          finish.arrive_and_wait();
        }
      });
  }
  ~Host() {
    stopping = true;
    start.arrive_and_wait();
    for (unsigned i = 1; i < width; ++i) workers[i - 1].join();
  }
  static void BL_CDECL run(void* user, uint32_t count, BLRetinueLane prepare,
                           BLRetinueLane paint, void* batch) noexcept {
    auto& h = *static_cast<Host*>(user);
    ++h.batches;
    h.lanes = count;
    h.data = batch;
    if (prepare) h.phase(prepare);
    if (h.pending_pixel) {
      *h.pending_pixel = 0xFF20AC40;
      h.pending_pixel = nullptr;
    }
    h.phase(paint);
  }
};

// Nineteen bands, including a partial final band, even with four lanes.
static constexpr int width = 319, height = 1153;
struct Target {
  std::unique_ptr<uint32_t[]> pixels = std::make_unique<uint32_t[]>(width * height);
  BLImage image;
  BLContext ctx;
  Target(unsigned lanes, Host* host) {
    for (int i = 0; i < width * height; ++i) pixels[i] = 0xFF182014;
    require(!image.create_from_data_mut(width, height, BL_FORMAT_PRGB32, pixels.get(), width * 4), "image");
    BLContextCreateInfo opt{};
    opt.thread_count = lanes;
    BLRetinueExecutor executor{host, Host::run};
    auto result = host ? bl_retinue_context_begin(&ctx, &image, &opt, &executor) : ctx.begin(image, opt);
    require(!result, "context begin");
  }
  void draw(int step, const BLPath& path) {
    require(!ctx.fill_rect(BLRectI{step, step, 20, 37}, BLRgba32(0x911294dd)), "box");
    // Alternate sparse and dense flushes. Hit every band with overlapping
    // translucent commands so a missing, duplicated or stale claim is visible.
    if (step == 1 || step == 2 || step == 4) {
      for (int i = 0; i != 149; ++i) {
        int y = (i * 43 + step) % height;
        require(!ctx.fill_rect(BLRectI{(i * 11) % 180, y, 128, 99}, BLRgba32(0x712300b0u + i)), "band");
      }
      require(!ctx.fill_rect(BLRectI{0, 0, 4, height}, BLRgba32(0x51461570)), "full column");
    }
    if (step != 0 && step != 2) {
      require(!ctx.save(), "save");
      require(!ctx.clip_to_rect(BLRectI{2, 7, 305, height - 14}), "clip");
      require(!ctx.scale(1., 4.75), "scale");
      for (int i = 0; i < 9; ++i) {
        require(!ctx.fill_path(BLPoint{double(i), double(step)}, path, BLRgba32(0x795f8717u + i)), "fill");
        require(!ctx.stroke_path(BLPoint{double(i), double(step + 2)}, path, BLRgba32(0x53a1529c)), "stroke");
      }
      require(!ctx.restore(), "restore");
    }
  }
};

int main() {
  BLPath path;
  require(!path.move_to(1., 4.), "move");
  for (int i = 1; i <= 160; ++i)
    require(!path.conic_to(i * 1.7, (i * 13) % 237, i * 1.81, (i * 41) % 233, 0.75), "conic");
  require(!path.close(), "close");
  for (auto lanes : {1u, 2u, 4u}) {
    for (auto workers : {1u, 2u, 4u}) {
      Host host(workers);
      uint32_t pixel = 0;
      BLImage source;
      require(!source.create_from_data_const(1, 1, BL_FORMAT_PRGB32, &pixel, 4), "source");
      Target direct(lanes, nullptr), hosted(lanes, &host);
      require(!hosted.ctx.flush(BL_CONTEXT_FLUSH_SYNC) && !host.batches, "empty batch dispatched work");
      for (int step = 0; step != 5; ++step) {
        const auto before = host.phases;
        const auto batches = host.batches;
        direct.draw(step, path);
        hosted.draw(step, path);
        // Source pixels are produced only at the batch boundary, including
        // a blit-only preparation and a final batch ended without flush().
        pixel = 0;
        host.pending_pixel = &pixel;
        require(!hosted.ctx.blit_image(BLPointI{310 + step, 250}, source), "blit");
        require(!direct.ctx.fill_rect(BLRectI{310 + step, 250, 1, 1}, BLRgba32(0xFF20AC40)), "reference");
        if (step < 4) {
          require(!direct.ctx.flush(BL_CONTEXT_FLUSH_SYNC) && !hosted.ctx.flush(BL_CONTEXT_FLUSH_SYNC), "flush");
          require(!direct.ctx.accumulated_error_flags() && !hosted.ctx.accumulated_error_flags(), "native errors");
        } else {
          require(!direct.ctx.end() && !hosted.ctx.end(), "end with pending work");
        }
        require(host.batches == batches + 1 && !host.pending_pixel, "wrong batch boundary");
        require(host.phases - before == (step == 0 || step == 2 ? 1u : 2u), "wrong native phase count");
        require(!std::memcmp(hosted.pixels.get(), direct.pixels.get(), width * height * sizeof(uint32_t)),
                "pixels differ from upstream worker path");
        require(hosted.pixels[10 * width + 10] != 0xFF182014, "empty control");
      }
    }
  }
  std::puts("45 pixel comparisons passed; 1/2/4 native lanes on 1/2/4 host participants");
}
