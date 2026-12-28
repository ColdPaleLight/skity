// Copyright 2021 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#include <atomic>
#include <iostream>
#include <skity/codec/codec.hpp>

#include "example/common/dawn/dawn_device.hpp"
#include "test/bench/common/bench_context.hpp"

namespace skity {
namespace {

class BenchContextDawn final : public BenchContext {
 public:
  BenchContextDawn() : BenchContext(nullptr) {
    gpu_context_ = dawn_.CreateContext(nullptr, OnError, &healthy_);
    if (gpu_context_) {
      gpu_context_->SetErrorCallback(
          [](GPUError, const char* message, void* data) {
            *static_cast<std::atomic<bool>*>(data) = false;
            std::cerr << message << std::endl;
          },
          &healthy_);
    }
  }

  ~BenchContextDawn() override { gpu_context_.reset(); }

  std::shared_ptr<BenchTarget> CreateTarget(
      BenchTarget::Options options) override {
    auto surface =
        dawn_.CreateSurface(GetGPUContext(), options.width, options.height,
                            options.aa == BenchTarget::kMSAA ? 4 : 1);
    if (!surface) {
      return {};
    }
    return std::make_shared<BenchTarget>(GetGPUContext(), std::move(surface),
                                         options);
  }

  void WaitTillFinished() override {
    auto queue = wgpuDeviceGetQueue(dawn_.GetDevice());
    WGPUQueueWorkDoneCallbackInfo callback =
        WGPU_QUEUE_WORK_DONE_CALLBACK_INFO_INIT;
    callback.mode = WGPUCallbackMode_WaitAnyOnly;
    auto result = std::make_shared<bool>(false);
    callback.userdata1 = new std::shared_ptr<bool>(result);
    callback.callback = [](WGPUQueueWorkDoneStatus status, WGPUStringView,
                           void* data, void*) {
      std::unique_ptr<std::shared_ptr<bool>> done(
          static_cast<std::shared_ptr<bool>*>(data));
      **done = status == WGPUQueueWorkDoneStatus_Success;
    };
    WGPUFutureWaitInfo wait = WGPU_FUTURE_WAIT_INFO_INIT;
    wait.future = wgpuQueueOnSubmittedWorkDone(queue, callback);
    wgpuQueueRelease(queue);
    if (wgpuInstanceWaitAny(dawn_.GetInstance(), 1, &wait, 5000000000ull) !=
            WGPUWaitStatus_Success ||
        !*result) {
      healthy_ = false;
    }
  }

  bool IsHealthy() const override { return healthy_ && !dawn_.IsLost(); }

  bool WriteToFile(std::shared_ptr<BenchTarget> target,
                   std::string path) override {
    auto pixels = target->ReadPixels();
    auto codec = Codec::MakePngCodec();
    auto encoded = pixels && codec ? codec->Encode(pixels.get()) : nullptr;
    return encoded && encoded->WriteToFile((path + ".png").c_str());
  }

 private:
  static void OnError(WGPUDevice const*, WGPUErrorType, WGPUStringView message,
                      void* data, void*) {
    *static_cast<std::atomic<bool>*>(data) = false;
    std::cerr << std::string(message.data, message.length) << std::endl;
  }

  std::atomic<bool> healthy_{true};
  example::DawnDevice dawn_;
};

}  // namespace

std::shared_ptr<BenchContext> CreateBenchContextDawn() {
  auto context = std::make_shared<BenchContextDawn>();
  return context->GetGPUContext() ? context : nullptr;
}

}  // namespace skity
