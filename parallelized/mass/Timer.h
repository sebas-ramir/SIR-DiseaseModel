// Timer utility for benchmarking
// Based on existing MASS Timer implementation

#ifndef _TIMER_H_
#define _TIMER_H_

#include <chrono>
#include <iostream>

class Timer {
public:
    Timer() : running(false) {}
    
    void start() {
        startTime = std::chrono::high_resolution_clock::now();
        running = true;
    }
    
    void stop() {
        endTime = std::chrono::high_resolution_clock::now();
        running = false;
    }
    
    // Returns elapsed time in milliseconds
    double getElapsedMs() const {
        auto end = running ? std::chrono::high_resolution_clock::now() : endTime;
        return std::chrono::duration<double, std::milli>(end - startTime).count();
    }
    
    // Returns elapsed time in microseconds
    long getElapsedUsec() const {
        auto end = running ? std::chrono::high_resolution_clock::now() : endTime;
        return std::chrono::duration_cast<std::chrono::microseconds>(end - startTime).count();
    }
    
    // Returns elapsed time in seconds
    double getElapsedSec() const {
        return getElapsedMs() / 1000.0;
    }

private:
    std::chrono::high_resolution_clock::time_point startTime;
    std::chrono::high_resolution_clock::time_point endTime;
    bool running;
};

#endif

