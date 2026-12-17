#pragma once
#include <openxr/openxr.h>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <thread>

namespace hi {
// xrWaitFrame has no timeout. Keep exactly one outstanding request, leaving
// xrBeginFrame, GL/D3D access and event processing on the render thread.
class FrameWait {
    std::mutex mutex;
    std::condition_variable changed;
    std::thread worker;
    enum Phase { Idle, Requested, Ready, Closing } phase = Idle;
    XrFrameState state{};
    XrResult result{};

    void run(XrSession session) {
        std::unique_lock<std::mutex> lock(mutex);
        for (;;) {
            changed.wait(lock, [&] { return phase == Requested || phase == Closing; });
            if (phase == Closing)
                return;
            lock.unlock();
            XrFrameWaitInfo info{XR_TYPE_FRAME_WAIT_INFO};
            state = {XR_TYPE_FRAME_STATE};
            result = xrWaitFrame(session, &info, &state);
            lock.lock();
            if (phase == Closing)
                return;
            phase = Ready;
            changed.notify_one();
        }
    }

  public:
    bool pending() {
        std::lock_guard<std::mutex> lock(mutex);
        return phase != Idle;
    }
    bool next(XrSession session, XrFrameState& frame, XrResult& code) {
        std::unique_lock<std::mutex> lock(mutex);
        if (!worker.joinable())
            worker = std::thread(&FrameWait::run, this, session);
        auto budget = std::chrono::milliseconds(phase == Idle ? 35 : 2);
        if (phase == Idle) {
            phase = Requested;
            changed.notify_one();
        }
        if (!changed.wait_for(lock, budget, [&] { return phase == Ready; }))
            return false;
        code = result;
        frame = state;
        phase = Idle;
        return true;
    }
    // The runtime must return ownership before the session can be destroyed.
    void stop() {
        if (!worker.joinable())
            return;
        {
            std::lock_guard<std::mutex> lock(mutex);
            phase = Closing;
            changed.notify_one();
        }
        worker.join();
    }
    ~FrameWait() { stop(); }
};
} // namespace hi
