#ifndef TRAJECTORY_WRITER_H
#define TRAJECTORY_WRITER_H

#include <cstdint>
#include <functional>

using namespace std;

// Both models report the initial counts and the counts after each completed day.
using TrajectoryWriter = function<void(int64_t day, int64_t susceptible,
                                            int64_t infectious, int64_t removed)>;

#endif  // TRAJECTORY_WRITER_H
