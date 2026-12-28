// Copyright 2021 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#include "src/gpu/web/gpu_queue_dawn.hpp"

#include <chrono>
#include <thread>

namespace skity {

bool WaitForDawnFuture(WGPUInstance instance, WGPUFuture future) {
  WGPUFutureWaitInfo info = WGPU_FUTURE_WAIT_INFO_INIT;
  info.future = future;
  const auto deadline =
      std::chrono::steady_clock::now() + std::chrono::seconds(5);
  do {
    auto status = wgpuInstanceWaitAny(instance, 1, &info, 0);
    if (status != WGPUWaitStatus_TimedOut) {
      return status == WGPUWaitStatus_Success;
    }
    std::this_thread::sleep_for(std::chrono::microseconds(100));
  } while (std::chrono::steady_clock::now() < deadline);
  return false;
}

namespace {

WGPUInstance GetInstance(WGPUDevice device) {
  auto adapter = wgpuDeviceGetAdapter(device);
  auto instance = wgpuAdapterGetInstance(adapter);
  wgpuAdapterRelease(adapter);
  return instance;
}

bool IsPending(WGPUInstance instance, WGPUFuture future) {
  WGPUFutureWaitInfo info = WGPU_FUTURE_WAIT_INFO_INIT;
  info.future = future;
  return wgpuInstanceWaitAny(instance, 1, &info, 0) == WGPUWaitStatus_TimedOut;
}

}  // namespace

bool IsDawnDeviceAlive(WGPUDevice device) {
  auto instance = GetInstance(device);
  const bool alive = IsPending(instance, wgpuDeviceGetLostFuture(device));
  wgpuInstanceRelease(instance);
  return alive;
}

DawnFrameQueue::DawnFrameQueue(WGPUDevice device) {
  instance_ = GetInstance(device);
  lost_ = wgpuDeviceGetLostFuture(device);
}

DawnFrameQueue::~DawnFrameQueue() { wgpuInstanceRelease(instance_); }

bool DawnFrameQueue::IsHealthy() const {
  return !failed_->load() && IsPending(instance_, lost_);
}

bool DawnFrameQueue::EndFrame(WGPUQueue queue) {
  if (!IsHealthy()) return false;
  // No Skity object or host userdata is captured by a spontaneous callback.
  WGPUQueueWorkDoneCallbackInfo callback =
      WGPU_QUEUE_WORK_DONE_CALLBACK_INFO_INIT;
  callback.mode = WGPUCallbackMode_AllowSpontaneous;
  callback.userdata1 = new Failed(failed_);
  callback.callback = [](WGPUQueueWorkDoneStatus status, WGPUStringView,
                         void* data, void*) {
    std::unique_ptr<Failed> failed(static_cast<Failed*>(data));
    if (status != WGPUQueueWorkDoneStatus_Success) {
      (*failed)->store(true);
    }
  };
  frames_[next_] = wgpuQueueOnSubmittedWorkDone(queue, callback);
  next_ = (next_ + 1) % frames_.size();
  if (frames_[next_].id && !WaitForDawnFuture(instance_, frames_[next_])) {
    failed_->store(true);
  }
  return IsHealthy();
}

}  // namespace skity
