// Copyright 2021 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#ifndef SRC_GPU_WEB_GPU_QUEUE_DAWN_HPP
#define SRC_GPU_WEB_GPU_QUEUE_DAWN_HPP

#include <webgpu/webgpu.h>

#include <array>
#include <atomic>
#include <memory>

namespace skity {

// The host may create an instance without TimedWaitAny. Only dispatch the
// requested future, never pump arbitrary application callbacks in a flush.
bool WaitForDawnFuture(WGPUInstance instance, WGPUFuture future);
bool IsDawnDeviceAlive(WGPUDevice device);

class DawnFrameQueue {
 public:
  explicit DawnFrameQueue(WGPUDevice device);
  ~DawnFrameQueue();
  DawnFrameQueue(const DawnFrameQueue&) = delete;
  DawnFrameQueue& operator=(const DawnFrameQueue&) = delete;

  bool IsHealthy() const;
  bool EndFrame(WGPUQueue queue);

 private:
  using Failed = std::shared_ptr<std::atomic<bool>>;
  Failed failed_ = std::make_shared<std::atomic<bool>>(false);
  WGPUInstance instance_ = nullptr;
  WGPUFuture lost_{};
  std::array<WGPUFuture, 3> frames_{};
  size_t next_ = 0;
};

}  // namespace skity

#endif  // SRC_GPU_WEB_GPU_QUEUE_DAWN_HPP
