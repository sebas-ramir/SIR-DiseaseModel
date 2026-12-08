#ifndef TRAJECTORY_WRITER_H
#define TRAJECTORY_WRITER_H

#include <cstdint>
#include <functional>
#include <ostream>
#include <stdexcept>

// Both models report the initial counts and the counts after each completed day.
using TrajectoryWriter = std::function<void(int64_t day, int64_t susceptible,
                                            int64_t infectious, int64_t removed)>;

/// Writes the trajectory as CSV to the given stream, emitting the header before the first record.
class CsvTrajectoryWriter {
public:
    explicit CsvTrajectoryWriter(std::ostream& out) : out_(out) {}

    void operator()(int64_t day, int64_t s, int64_t i, int64_t r) {
        if (!headerWritten_) {
            out_ << "day,S,I,R\n";
            headerWritten_ = true;
        }
        out_ << day << ',' << s << ',' << i << ',' << r << '\n';
        if (!out_) {
            throw std::runtime_error("Failed while writing the trajectory.");
        }
    }

    /// Flushes the stream and reports a failure.
    void finish() {
        out_.flush();
        if (!out_) {
            throw std::runtime_error("Failed while flushing the trajectory.");
        }
    }

private:
    std::ostream& out_;
    bool headerWritten_ = false;
};

#endif  // TRAJECTORY_WRITER_H
