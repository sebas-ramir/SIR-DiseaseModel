#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <map>
#include <stdexcept>
#include <string>
#include <vector>

#include "graph_input.cpp"
#include "graph_sir.cpp"
#include "population_sir.cpp"
#include "seeded_draw.cpp"

using namespace std;

/// Thrown for a bad command line; the runner prints it with the usage text and exits with status 2.
class UsageError : public runtime_error {
public:
    using runtime_error::runtime_error;
};

/// Prints the usage text to standard error.
static void printUsage() {
    cerr << "usage:\n"
            "  sequential_run graph [--adj F | --weighted F | --profiles F --relationships F]\n"
            "                       [--beta=v] [--K=v] [--gamma=v] [--prev=v] [--seed=v] [--maxIter=v]\n"
            "  sequential_run population --N v --I0 v [--R0 v] --beta v --gamma v --maxIter v\n"
            "Default graph input is data/pokec/pokec.adj. Output is CSV on standard output.\n";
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
            } else if (i + 1 < args.size()) {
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
    char* end = nullptr;
    const double value = strtod(text.c_str(), &end);
    if (text.empty() || end != text.c_str() + text.size()) {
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

/// Writes the trajectory as CSV to standard output, emitting the header before the first record.
class CsvTrajectoryWriter {
public:
    explicit CsvTrajectoryWriter(ostream& out) : out_(out) {}

    void operator()(int64_t day, int64_t s, int64_t i, int64_t r) {
        if (!headerWritten_) {
            out_ << "day,S,I,R\n";
            headerWritten_ = true;
        }
        out_ << day << ',' << s << ',' << i << ',' << r << '\n';
        if (!out_) {
            throw runtime_error("Failed while writing the trajectory.");
        }
    }

    /// Flushes the stream and reports a failure.
    void finish() {
        out_.flush();
        if (!out_) {
            throw runtime_error("Failed while flushing the trajectory.");
        }
    }

private:
    ostream& out_;
    bool headerWritten_ = false;
};

/// Reads the required option, or throws UsageError.
static string requireOption(Options& options, const string& name) {
    string value;
    if (!options.take(name, value)) {
        throw UsageError("missing required option --" + name);
    }
    return value;
}

/// Runs the population model from the command line.
static void runPopulation(Options& options) {
    const int64_t n = parseCountOption("N", requireOption(options, "N"));
    const int64_t initialInfectious = parseCountOption("I0", requireOption(options, "I0"));
    const double beta = parseDoubleOption("beta", requireOption(options, "beta"));
    const double gamma = parseDoubleOption("gamma", requireOption(options, "gamma"));
    const int64_t maxDays = parseCountOption("maxIter", requireOption(options, "maxIter"));
    int64_t initialRemoved = 0;
    string text;
    if (options.take("R0", text)) {
        initialRemoved = parseCountOption("R0", text);
    }
    options.requireNoneLeft();

    CsvTrajectoryWriter writer(cout);
    SIR_Sequential(n, initialInfectious, initialRemoved, beta, gamma, maxDays, std::ref(writer));
    writer.finish();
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

/// Loads the contact graph from the one input form the options select.
/// Throws UsageError for conflicting or incomplete input options.
static ContactGraph loadGraph(Options& options) {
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
        return Read_Profile_And_Relationship_Files(profiles, relationships);
    }
    if (hasWeighted) {
        return Read_Weighted_Adjacency(weighted);
    }
    return Read_Prepared_Adjacency(hasAdj ? adj : "data/pokec/pokec.adj");
}

/// Runs the graph model from the command line.
static void runGraph(Options& options) {
    const GraphParameters parameters = readGraphParameters(options);
    try {
        validateGraphParameters(parameters);
    } catch (const invalid_argument& e) {
        throw UsageError(e.what());
    }

    const ContactGraph graph = loadGraph(options);
    cerr << "Loaded " << graph.vertexCount << " vertices, " << graph.neighbors.size() / 2 << " contacts.\n";

    CsvTrajectoryWriter writer(cout);
    const SeededDraw draw(parameters.seed);
    Simulate_Graph(graph, parameters, draw, std::ref(writer));
    writer.finish();
}

int main(int argc, char** argv) {
    const vector<string> args(argv, argv + argc);
    try {
        if (args.size() < 2) {
            throw UsageError("choose a model: graph or population");
        }
        Options options(args, 2);
        if (args[1] == "population") {
            runPopulation(options);
        } else if (args[1] == "graph") {
            runGraph(options);
        } else {
            throw UsageError("unknown model '" + args[1] + "'");
        }
    } catch (const UsageError& e) {
        cerr << "error: " << e.what() << "\n";
        printUsage();
        return 2;
    } catch (const invalid_argument& e) {
        // Out-of-range population inputs are reported before any output is written.
        cerr << "error: " << e.what() << "\n";
        return 2;
    } catch (const exception& e) {
        cerr << "error: " << e.what() << "\n";
        return 1;
    }
    return 0;
}
