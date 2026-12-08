#ifndef SIR_TIMER_H
#define SIR_TIMER_H

#include <chrono>

class Timer {
public:
    void start() {
        startTime_ = Clock::now();
        running_ = true;
    }

    void stop() {
        if (running_) {
            endTime_ = Clock::now();
            running_ = false;
        }
    }

    double getElapsedMs() const {
        return std::chrono::duration<double, std::milli>(elapsed()).count();
    }

    long getElapsedUsec() const {
        return std::chrono::duration_cast<std::chrono::microseconds>(elapsed()).count();
    }

    double getElapsedSec() const {
        return std::chrono::duration<double>(elapsed()).count();
    }

private:
    using Clock = std::chrono::steady_clock;
    Clock::time_point startTime_{};
    Clock::time_point endTime_{};
    bool running_ = false;

    Clock::duration elapsed() const {
        return (running_ ? Clock::now() : endTime_) - startTime_;
    }
};

#endif  // SIR_TIMER_H
