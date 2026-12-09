#if 0
# Bash runs this block when the source is invoked directly. C++ skips it.
set -eu
repo=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
mkdir -p "$repo/build"
scratch=$(mktemp -d "$repo/build/.sequential-run.XXXXXXXX")
trap 'rm -f "$scratch/sequential_run"; rmdir "$scratch"' EXIT
"${CXX:-g++}" -std=c++17 -O2 -ffp-contract=off "$repo/sequential/sequential_run.cpp" -o "$scratch/sequential_run"
if [ "$#" -eq 0 ]; then cd "$repo"; fi
"$scratch/sequential_run" "$@"
exit "$?"
#endif

#include <cerrno>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <ctime>
#include <filesystem>
#include <iomanip>
#include <iostream>
#include <limits>
#include <map>
#include <memory>
#include <sstream>
#include <stdexcept>
#include <string>
#include <system_error>
#include <vector>

#include <fcntl.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>

#include "graph_input.cpp"
#include "graph_sir.cpp"
#include "seeded_draw.h"
#include "timer.h"

using namespace std;

/// Thrown for a bad command line; the runner prints it with the usage text and exits with status 2.
class UsageError : public runtime_error {
public:
    using runtime_error::runtime_error;
};

/// Prints the usage text to standard error.
static void printUsage() {
    cerr << "usage:\n"
            "  ./sequential/sequential_run.cpp   (benchmark all five graphs, three trials each)\n"
            "  sequential_run graph [--adj F | --weighted F | --profiles F --relationships F]\n"
            "                       [--beta=v] [--K=v] [--gamma=v] [--prev=v] [--seed=v] [--maxIter=v]\n"
            "                       [--format labeled|csv] [--benchmark-csv FILE]\n"
            "The graph subcommand defaults to data/pokec/pokec.adj. Output is labeled in a terminal and CSV when redirected.\n";
}

/// The "--name value" or "--name=value" options of one command line.
class Options {
public:
    /// Collects every option after the subcommand. Throws UsageError for a malformed or repeated option.
    Options(const vector<string>& args, size_t start) {
        for (size_t i = start; i < args.size(); ++i) {
            const string& arg = args[i];
            if (arg.compare(0, 2, "--") != 0 || arg.size() == 2) {
                throw UsageError("unexpected argument '" + arg + "'");
            }
            string name = arg.substr(2);
            string value;
            const size_t equals = name.find('=');
            if (equals != string::npos) {
                value = name.substr(equals + 1);
                name.resize(equals);
            } else if (i + 1 < args.size() && args[i + 1].compare(0, 2, "--") != 0) {
                value = args[++i];
            } else {
                throw UsageError("option --" + name + " needs a value");
            }
            if (!values_.emplace(name, value).second) {
                throw UsageError("option --" + name + " given more than once");
            }
        }
    }

    /// Removes and returns the option's value, or returns false if it was not given.
    bool take(const string& name, string& value) {
        const auto it = values_.find(name);
        if (it == values_.end()) {
            return false;
        }
        value = it->second;
        values_.erase(it);
        return true;
    }

    /// Throws UsageError for any option that was never taken.
    void requireNoneLeft() const {
        if (!values_.empty()) {
            throw UsageError("unknown option --" + values_.begin()->first);
        }
    }

private:
    map<string, string> values_;
};

/// Parses a finite floating-point number occupying the whole text.
static double parseDoubleOption(const string& name, const string& text) {
    double value;
    if (!parseDouble(text, value)) {
        throw UsageError("--" + name + " must be a number, got '" + text + "'");
    }
    return value;
}

/// Parses an unsigned integer that also fits in a signed 64-bit count.
static int64_t parseCountOption(const string& name, const string& text) {
    uint64_t value = 0;
    if (!parseUnsigned(text, value) || value > static_cast<uint64_t>(INT64_MAX)) {
        throw UsageError("--" + name + " must be a nonnegative integer, got '" + text + "'");
    }
    return static_cast<int64_t>(value);
}

/// Parses an unsigned 64-bit integer.
static uint64_t parseSeedOption(const string& name, const string& text) {
    uint64_t value = 0;
    if (!parseUnsigned(text, value)) {
        throw UsageError("--" + name + " must be an unsigned 64-bit integer, got '" + text + "'");
    }
    return value;
}

/// Reads the optional graph model options into the parameters.
static GraphParameters readGraphParameters(Options& options) {
    GraphParameters parameters;
    string text;
    if (options.take("beta", text)) parameters.beta = parseDoubleOption("beta", text);
    if (options.take("K", text)) parameters.K = parseDoubleOption("K", text);
    if (options.take("gamma", text)) parameters.gamma = parseDoubleOption("gamma", text);
    if (options.take("prev", text)) parameters.prev = parseDoubleOption("prev", text);
    if (options.take("seed", text)) parameters.seed = parseSeedOption("seed", text);
    if (options.take("maxIter", text)) parameters.maxIter = parseCountOption("maxIter", text);
    return parameters;
}

struct GraphInput {
    string format;
    string path;
    string relationships;

    ContactGraph load() const {
        if (format == "profiles_relationships") return Read_Profile_And_Relationship_Files(path, relationships);
        if (format == "weighted") return Read_Weighted_Adjacency(path);
        return Read_Prepared_Adjacency(path);
    }
};

/// Resolve the input before starting the loading timer.
static GraphInput readGraphInput(Options& options) {
    string adj, weighted, profiles, relationships;
    const bool hasAdj = options.take("adj", adj);
    const bool hasWeighted = options.take("weighted", weighted);
    const bool hasProfiles = options.take("profiles", profiles);
    const bool hasRelationships = options.take("relationships", relationships);

    if (hasProfiles != hasRelationships) {
        throw UsageError("--profiles and --relationships must be given together");
    }
    const int forms = (hasAdj ? 1 : 0) + (hasWeighted ? 1 : 0) + (hasProfiles ? 1 : 0);
    if (forms > 1) {
        throw UsageError("choose exactly one graph input: --adj, --weighted, or --profiles with --relationships");
    }
    options.requireNoneLeft();

    if (hasProfiles) {
        return {"profiles_relationships", profiles, relationships};
    }
    if (hasWeighted) {
        return {"weighted", weighted, {}};
    }
    return {"adj", hasAdj ? adj : "data/pokec/pokec.adj", {}};
}

static void writeTrajectoryRow(bool labeled, int64_t day, int64_t susceptible, int64_t infectious, int64_t removed) {
    if (labeled) {
        cout << "Day: " << day << ", Susceptible: " << susceptible
             << ", Infectious: " << infectious << ", Removed: " << removed << '\n';
    } else {
        if (day == initialGraphDay) cout << "day,S,I,R\n";
        cout << day << ',' << susceptible << ',' << infectious << ',' << removed << '\n';
    }
    if (!cout) {
        throw runtime_error("Failed while writing the trajectory.");
    }
}

static string formatUtc(chrono::system_clock::time_point time) {
    const auto seconds = chrono::floor<chrono::seconds>(time);
    const auto milliseconds = chrono::duration_cast<chrono::milliseconds>(time - seconds);
    const time_t timestamp = chrono::system_clock::to_time_t(seconds);
    tm utc{};
    if (!gmtime_r(&timestamp, &utc)) throw runtime_error("Cannot format benchmark timestamp.");
    ostringstream out;
    out << put_time(&utc, "%Y-%m-%dT%H:%M:%S") << '.' << setfill('0') << setw(3) << milliseconds.count() << 'Z';
    return out.str();
}

static constexpr char benchmarkHeader[] =
    "implementation,mode,compute_nodes,processes,threads,input_format,input_path,relationships_path,"
    "vertices,undirected_contacts,beta,K,gamma,prev,seed,maxIter,start_utc,end_utc,load_ms,simulation_ms,"
    "total_ms,completed_updates,final_day,final_S,final_I,final_R,stop_reason\n";

/// A benchmark CSV that is open, locked and known to accept another row. Closing it releases the lock.
struct BenchmarkFile {
    unique_ptr<FILE, int (*)(FILE*)> file;
    off_t size;
};

/// Locks an open benchmark CSV (LOCK_SH or LOCK_EX) and checks that it is a regular file that is empty or has the
/// expected header and a complete final row.
/// <returns>The current file size.</returns>
static off_t lockAndValidateBenchmark(int fd, int lock, const string& context) {
    while (flock(fd, lock) < 0) {
        if (errno != EINTR) throw system_error(errno, generic_category(), context);
    }
    struct stat info{};
    if (fstat(fd, &info) < 0) throw system_error(errno, generic_category(), context);
    if (!S_ISREG(info.st_mode)) throw runtime_error(context + " must be a regular file.");
    if (info.st_size > 0) {
        char existing[sizeof(benchmarkHeader)]{};
        char last;
        if (pread(fd, existing, sizeof(benchmarkHeader) - 1, 0) != sizeof(benchmarkHeader) - 1 ||
            string(existing) != benchmarkHeader || pread(fd, &last, 1, info.st_size - 1) != 1 || last != '\n') {
            throw runtime_error(context + " has an incompatible header or incomplete final row.");
        }
    }
    return info.st_size;
}

/// Checks before the run that a row can be appended to the benchmark CSV, without creating or changing anything,
/// so a run that fails leaves nothing behind.
static void checkBenchmark(const string& path) {
    const string context = "benchmark CSV '" + path + "'";
    struct stat info{};
    if (stat(path.c_str(), &info) < 0) {
        if (errno != ENOENT) throw system_error(errno, generic_category(), context);
        // The file will be created after the run, so its directory must exist and be writable.
        const size_t slash = path.find_last_of('/');
        const string directory = slash == string::npos ? "." : slash == 0 ? "/" : path.substr(0, slash);
        if (access(directory.c_str(), W_OK | X_OK) < 0) throw system_error(errno, generic_category(), context);
        return;
    }
    if (!S_ISREG(info.st_mode)) throw runtime_error(context + " must be a regular file.");
    if (access(path.c_str(), W_OK) < 0) throw system_error(errno, generic_category(), context);
    unique_ptr<FILE, int (*)(FILE*)> file(fopen(path.c_str(), "r"), fclose);
    if (!file) throw system_error(errno, generic_category(), context);
    lockAndValidateBenchmark(fileno(file.get()), LOCK_SH, context);
}

/// Hold the lock across checking the header and appending the complete record.
static void appendBenchmark(const string& path, const string& row) {
    const string context = "benchmark CSV '" + path + "'";
    unique_ptr<FILE, int (*)(FILE*)> file(fopen(path.c_str(), "a+"), fclose);
    if (!file) throw system_error(errno, generic_category(), context);
    const int fd = fileno(file.get());
    const off_t size = lockAndValidateBenchmark(fd, LOCK_EX, context);

    const string record = size == 0 ? benchmarkHeader + row : row;
    size_t written = 0;
    while (written < record.size()) {
        const ssize_t n = write(fd, record.data() + written, record.size() - written);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) {
            const int error = n < 0 ? errno : EIO;
            if (written && ftruncate(fd, size) < 0) {
                throw system_error(errno, generic_category(), "Cannot roll back partial " + context);
            }
            throw system_error(error, generic_category(), context);
        }
        written += static_cast<size_t>(n);
    }
    if (fclose(file.release()) != 0) throw system_error(errno, generic_category(), context);
}

/// Runs the graph model from the command line.
static void runGraph(Options& options) {
    const GraphParameters parameters = readGraphParameters(options);
    try {
        validateGraphParameters(parameters);
    } catch (const invalid_argument& e) {
        throw UsageError(e.what());
    }

    string benchmarkPath;
    if (options.take("benchmark-csv", benchmarkPath) && benchmarkPath.empty()) {
        throw UsageError("--benchmark-csv needs a file path");
    }
    string format = isatty(STDOUT_FILENO) ? "labeled" : "csv";
    if (options.take("format", format) && format != "labeled" && format != "csv") {
        throw UsageError("--format must be labeled or csv");
    }
    const bool labeled = format == "labeled";
    const GraphInput input = readGraphInput(options);
    if (!benchmarkPath.empty()) {
        checkBenchmark(benchmarkPath);  // fail now rather than after the whole run
    }
    Timer total;
    const string startUtc = formatUtc(chrono::system_clock::now());
    cerr << "[METRIC] Start time = " << startUtc << '\n';
    total.start();
    const ContactGraph graph = input.load();
    const double loadMs = total.getElapsedMs();
    const auto contacts = graph.neighbors.size() / 2;
    cerr << "Loaded " << graph.vertexCount << " vertices, " << contacts << " contacts.\n";

    const SeededDraw draw(parameters.seed);
    int64_t finalDay = initialGraphDay;
    StateCounts finalCounts;
    Simulate_Graph(graph, parameters, draw, [&](int64_t day, int64_t s, int64_t i, int64_t r) {
        writeTrajectoryRow(labeled, day, s, i, r);
        finalDay = day;
        finalCounts = {s, i, r};
    });
    if (!cout.flush()) {
        throw runtime_error("Failed while flushing the trajectory.");
    }
    total.stop();
    const string endUtc = formatUtc(chrono::system_clock::now());
    const double totalMs = total.getElapsedMs();
    cerr << "[METRIC] End time = " << endUtc << '\n'
         << "[METRIC] Elapsed time = " << fixed << setprecision(6) << totalMs << " ms\n";

    if (!benchmarkPath.empty()) {
        ostringstream row;
        row << "sequential,local,1,1,1," << input.format << ','
            << quoted(input.path, '"', '"') << ',' << quoted(input.relationships, '"', '"') << ','
            << graph.vertexCount << ',' << contacts << ',' << setprecision(numeric_limits<double>::max_digits10)
            << parameters.beta << ',' << parameters.K << ',' << parameters.gamma << ',' << parameters.prev << ','
            << parameters.seed << ',' << parameters.maxIter << ',' << startUtc << ',' << endUtc << ','
            << fixed << setprecision(6) << loadMs << ',' << totalMs - loadMs << ',' << totalMs << ','
            << finalDay + 1 << ',' << finalDay << ',' << finalCounts.s << ',' << finalCounts.i << ',' << finalCounts.r
            << ',' << (finalCounts.i == 0 ? "extinction" : "max_iterations") << '\n';
        appendBenchmark(benchmarkPath, row.str());
    }
}

int main(int argc, char** argv) {
    const vector<string> args(argv, argv + argc);
    try {
        if (args.size() < 2) {
            filesystem::create_directories("build");
            // Bash inherits the lock across exec. The OS releases it when the suite exits.
            const int lock = open("build/.sequential-benchmark.lock", O_CREAT | O_RDWR, 0666);
            if (lock < 0) throw system_error(errno, generic_category(), "Cannot open suite lock");
            if (flock(lock, LOCK_EX | LOCK_NB) < 0) {
                if (errno == EWOULDBLOCK) throw runtime_error("Another sequential benchmark is running in this checkout.");
                throw system_error(errno, generic_category(), "Cannot lock the benchmark suite");
            }
            execlp("bash", "bash", "sequential/benchmark.sh", argv[0], static_cast<char*>(nullptr));
            throw system_error(errno, generic_category(), "Cannot launch the benchmark suite with Bash");
        }
        if (args[1] != "graph") {
            throw UsageError("unknown model '" + args[1] + "'");
        }
        Options options(args, 2);
        runGraph(options);
    } catch (const UsageError& e) {
        cerr << "error: " << e.what() << "\n";
        printUsage();
        return 2;
    } catch (const invalid_argument& e) {
        cerr << "error: " << e.what() << "\n";
        return 2;
    } catch (const exception& e) {
        cerr << "error: " << e.what() << "\n";
        return 1;
    }
    return 0;
}
