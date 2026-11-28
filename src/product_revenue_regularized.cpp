#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <limits>
#include <numeric>
#include <queue>
#include <random>
#include <sstream>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#include <omp.h>

namespace {

constexpr std::size_t kLabels = 3;
constexpr double kAlphaMin = 0.25;
constexpr double kAlphaMax = 0.75;
constexpr double kGreedyLambda = 2.0;
constexpr double kThresholdEpsilon = 0.10;
constexpr double kThresholdLambda = 2.0 - kThresholdEpsilon;
using Node = std::uint32_t;
using Assignment = std::vector<std::uint8_t>;

struct Options {
    std::string dataset = "unspecified";
    std::string input;
    std::string output;
    double budget_fraction = 0.0;
    double rho = 0.50;
    int replicate = 0;
    std::uint64_t seed = 20260907ULL;
    std::uint64_t alpha_seed_base = 20260908ULL;
    std::uint64_t cost_seed_base = 20260909ULL;
    bool supplemental_only = false;
    int threads = 0;
};

[[noreturn]] void fail(const std::string& message) {
    throw std::runtime_error(message);
}

std::string require_value(int& index, int argc, char** argv,
                          const std::string& option) {
    if (++index >= argc) fail("missing value after " + option);
    return argv[index];
}

double parse_double(const std::string& text, const std::string& option) {
    try {
        const double value = std::stod(text);
        if (!std::isfinite(value)) fail(option + " must be finite");
        return value;
    } catch (const std::exception&) {
        fail("invalid number for " + option + ": " + text);
    }
}

int parse_nonnegative_int(const std::string& text, const std::string& option) {
    try {
        const int value = std::stoi(text);
        if (value < 0) fail(option + " must be nonnegative");
        return value;
    } catch (const std::exception&) {
        fail("invalid integer for " + option + ": " + text);
    }
}

std::uint64_t parse_u64(const std::string& text, const std::string& option) {
    try {
        return std::stoull(text);
    } catch (const std::exception&) {
        fail("invalid unsigned integer for " + option + ": " + text);
    }
}

void print_usage(std::ostream& out) {
    out << "Usage: product_revenue_regularized --dataset NAME --input FILE "
        << "--budget-frac BETA --output FILE [options]\n"
        << "Options: --rho RHO --replicate R --seed S "
        << "--alpha-seed S --cost-seed S --threads N [--supplemental-only]\n";
}

Options parse_options(int argc, char** argv) {
    Options options;
    for (int index = 1; index < argc; ++index) {
        const std::string option = argv[index];
        if (option == "--help" || option == "-h") {
            print_usage(std::cout);
            std::exit(0);
        } else if (option == "--dataset") {
            options.dataset = require_value(index, argc, argv, option);
        } else if (option == "--input") {
            options.input = require_value(index, argc, argv, option);
        } else if (option == "--output") {
            options.output = require_value(index, argc, argv, option);
        } else if (option == "--budget-frac") {
            options.budget_fraction = parse_double(
                require_value(index, argc, argv, option), option);
        } else if (option == "--rho") {
            options.rho = parse_double(
                require_value(index, argc, argv, option), option);
        } else if (option == "--replicate") {
            options.replicate = parse_nonnegative_int(
                require_value(index, argc, argv, option), option);
        } else if (option == "--seed") {
            options.seed = parse_u64(require_value(index, argc, argv, option), option);
        } else if (option == "--alpha-seed") {
            options.alpha_seed_base = parse_u64(
                require_value(index, argc, argv, option), option);
        } else if (option == "--cost-seed") {
            options.cost_seed_base = parse_u64(
                require_value(index, argc, argv, option), option);
        } else if (option == "--supplemental-only") {
            options.supplemental_only = true;
        } else if (option == "--threads") {
            options.threads = parse_nonnegative_int(
                require_value(index, argc, argv, option), option);
        } else {
            fail("unknown option: " + option);
        }
    }
    if (options.dataset.empty()) fail("--dataset must not be empty");
    if (options.input.empty()) fail("--input is required");
    if (options.output.empty()) fail("--output is required");
    if (!(options.budget_fraction > 0.0 && options.budget_fraction <= 1.0)) {
        fail("--budget-frac must be in (0, 1]");
    }
    if (!(options.rho >= 0.0) || !std::isfinite(options.rho)) {
        fail("--rho must be nonnegative and finite");
    }
    return options;
}

std::uint64_t splitmix64(std::uint64_t x) {
    x += 0x9e3779b97f4a7c15ULL;
    x = (x ^ (x >> 30U)) * 0xbf58476d1ce4e5b9ULL;
    x = (x ^ (x >> 27U)) * 0x94d049bb133111ebULL;
    return x ^ (x >> 31U);
}

double unit_interval(std::uint64_t x) {
    return static_cast<double>(x >> 11U) *
           (1.0 / static_cast<double>(1ULL << 53U));
}

std::uint64_t derived_seed(std::uint64_t seed, std::uint64_t domain) {
    return splitmix64(seed ^ splitmix64(domain));
}

std::uint64_t stable_string_hash(const std::string& text) {
    std::uint64_t hash = 1469598103934665603ULL;
    for (const unsigned char character : text) {
        hash ^= static_cast<std::uint64_t>(character);
        hash *= 1099511628211ULL;
    }
    return hash;
}

std::uint64_t pair_key(Node source, Node target) {
    return (static_cast<std::uint64_t>(source) << 32U) |
           static_cast<std::uint64_t>(target);
}

struct Arc {
    Node dst = 0;
    double weight = 0.0;
};

struct Graph {
    std::size_t n = 0;
    std::size_t m = 0;
    std::vector<std::vector<Arc>> out;
};

Graph load_graph(const std::string& path) {
    std::ifstream input(path);
    if (!input) fail("cannot open input graph: " + path);

    std::unordered_map<std::uint64_t, Node> remap;
    std::unordered_set<std::uint64_t> seen_arcs;
    std::vector<std::pair<Node, Node>> arcs;
    std::string line;

    auto get_node = [&remap](std::uint64_t original) -> Node {
        const auto found = remap.find(original);
        if (found != remap.end()) return found->second;
        if (remap.size() >= static_cast<std::size_t>(std::numeric_limits<Node>::max())) {
            fail("graph has too many nodes for this artifact");
        }
        const Node id = static_cast<Node>(remap.size());
        remap.emplace(original, id);
        return id;
    };
    auto add_arc = [&seen_arcs, &arcs](Node source, Node target) {
        if (source == target) return;
        if (seen_arcs.insert(pair_key(source, target)).second) {
            arcs.emplace_back(source, target);
        }
    };

    std::size_t line_number = 0;
    while (std::getline(input, line)) {
        ++line_number;
        const auto first = line.find_first_not_of(" \t\r\n");
        if (first == std::string::npos || line[first] == '#' ||
            line[first] == '%') continue;
        if (line.compare(first, 2, "//") == 0) continue;

        std::istringstream parser(line.substr(first));
        long long source_raw = -1;
        long long target_raw = -1;
        if (!(parser >> source_raw >> target_raw)) {
            fail("cannot parse edge at line " + std::to_string(line_number) +
                 " of " + path);
        }
        if (source_raw < 0 || target_raw < 0) {
            fail("negative node identifier at line " + std::to_string(line_number));
        }
        const Node source = get_node(static_cast<std::uint64_t>(source_raw));
        const Node target = get_node(static_cast<std::uint64_t>(target_raw));
        add_arc(source, target);
    }
    if (arcs.empty()) fail("input graph contains no retained arcs: " + path);

    Graph graph;
    graph.n = remap.size();
    graph.m = arcs.size();
    graph.out.assign(graph.n, {});
    std::vector<std::size_t> indegree(graph.n, 0);
    for (const auto& arc : arcs) ++indegree[arc.second];
    for (const auto& arc : arcs) {
        const double weight = 1.0 / static_cast<double>(indegree[arc.second]);
        graph.out[arc.first].push_back(Arc{arc.second, weight});
    }
    return graph;
}

std::vector<double> make_alpha(const Graph& graph, std::uint64_t seed) {
    std::vector<double> alpha(graph.n * kLabels, 0.0);
    for (Node node = 0; node < graph.n; ++node) {
        for (std::size_t label = 0; label < kLabels; ++label) {
            const std::uint64_t domain =
                static_cast<std::uint64_t>(node) * kLabels + label +
                0x243f6a8885a308d3ULL;
            alpha[node * kLabels + label] =
                kAlphaMin + (kAlphaMax - kAlphaMin) *
                unit_interval(derived_seed(seed, domain));
        }
    }
    return alpha;
}

std::vector<double> singleton_values(const Graph& graph,
                                     const std::vector<double>& alpha) {
    std::vector<double> values(graph.n * kLabels, 0.0);
    for (Node source = 0; source < graph.n; ++source) {
        for (std::size_t label = 0; label < kLabels; ++label) {
            double value = 0.0;
            for (const Arc& arc : graph.out[source]) {
                value += std::pow(arc.weight, alpha[arc.dst * kLabels + label]);
            }
            values[source * kLabels + label] = value;
        }
    }
    return values;
}

struct CostData {
    std::vector<double> costs;
    double scale = 0.0;
};

CostData make_costs(const Graph& graph, const std::vector<double>& singletons,
                   double rho, std::uint64_t seed) {
    std::vector<double> best(graph.n, 0.0);
    for (Node node = 0; node < graph.n; ++node) {
        for (std::size_t label = 0; label < kLabels; ++label) {
            best[node] = std::max(best[node], singletons[node * kLabels + label]);
        }
    }
    std::vector<double> sorted = best;
    std::sort(sorted.begin(), sorted.end());
    const std::size_t middle = sorted.size() / 2;
    double scale = sorted[middle];
    if (sorted.size() % 2 == 0) {
        scale = 0.5 * (sorted[middle - 1] + sorted[middle]);
    }
    if (!(scale > 0.0)) fail("product-revenue singleton scale is not positive");

    CostData result;
    result.scale = scale;
    result.costs.resize(graph.n, 0.0);
    for (Node node = 0; node < graph.n; ++node) {
        const double u = unit_interval(derived_seed(
            seed, static_cast<std::uint64_t>(node) + 0x517cc1b727220a95ULL));
        result.costs[node] = rho * scale * (0.5 + u);
    }
    return result;
}

class ProductRevenueState {
public:
    ProductRevenueState(const Graph& graph, const std::vector<double>& alpha)
        : graph_(graph), alpha_(alpha), aggregate_(graph.n * kLabels, 0.0) {}

    double marginal(Node source, std::size_t label) const {
        if (label >= kLabels) fail("invalid product label");
        double delta = 0.0;
        for (const Arc& arc : graph_.out[source]) {
            const std::size_t index = arc.dst * kLabels + label;
            const double old_value = aggregate_[index];
            const double new_value = old_value + arc.weight;
            const double exponent = alpha_[index];
            delta += std::pow(new_value, exponent) - std::pow(old_value, exponent);
        }
        return delta;
    }

    void assign(Node source, std::size_t label) {
        if (label >= kLabels) fail("invalid product label");
        for (const Arc& arc : graph_.out[source]) {
            const std::size_t index = arc.dst * kLabels + label;
            const double old_value = aggregate_[index];
            const double new_value = old_value + arc.weight;
            aggregate_[index] = new_value;
            value_ += std::pow(new_value, alpha_[index]) -
                      std::pow(old_value, alpha_[index]);
        }
    }

    double value() const { return value_; }

private:
    const Graph& graph_;
    const std::vector<double>& alpha_;
    std::vector<double> aggregate_;
    double value_ = 0.0;
};

double evaluate_assignment(const Graph& graph, const std::vector<double>& alpha,
                           const Assignment& assignment) {
    if (assignment.size() != graph.n) fail("assignment has the wrong size");
    std::vector<double> aggregate(graph.n * kLabels, 0.0);
    for (Node source = 0; source < graph.n; ++source) {
        const std::uint8_t raw_label = assignment[source];
        if (raw_label == 0) continue;
        if (raw_label > kLabels) fail("assignment contains an invalid label");
        const std::size_t label = raw_label - 1;
        for (const Arc& arc : graph.out[source]) {
            aggregate[arc.dst * kLabels + label] += arc.weight;
        }
    }
    double value = 0.0;
    for (Node target = 0; target < graph.n; ++target) {
        for (std::size_t label = 0; label < kLabels; ++label) {
            const std::size_t index = target * kLabels + label;
            if (aggregate[index] > 0.0) {
                value += std::pow(aggregate[index], alpha[index]);
            }
        }
    }
    return value;
}

double selected_cost(const Assignment& assignment,
                     const std::vector<double>& costs) {
    double total = 0.0;
    for (std::size_t node = 0; node < assignment.size(); ++node) {
        if (assignment[node] != 0) total += costs[node];
    }
    return total;
}

struct Candidate {
    bool valid = false;
    double score = -std::numeric_limits<double>::infinity();
    double delta = 0.0;
    Node node = 0;
    std::uint8_t label = 0;
};

struct SupportCandidate {
    double score = -std::numeric_limits<double>::infinity();
    double delta = 0.0;
    Node node = 0;
    std::uint8_t label = 0;
    std::size_t updated_round = 0;
};

struct SupportLowerPriority {
    bool operator()(const SupportCandidate& left,
                    const SupportCandidate& right) const {
        if (left.score != right.score) return left.score < right.score;
        if (left.updated_round != right.updated_round) {
            return left.updated_round > right.updated_round;
        }
        if (left.node != right.node) return left.node > right.node;
        return left.label > right.label;
    }
};

bool better(const Candidate& left, const Candidate& right) {
    if (!left.valid) return false;
    if (!right.valid) return true;
    if (left.score != right.score) return left.score > right.score;
    if (left.node != right.node) return left.node < right.node;
    return left.label < right.label;
}

struct Outcome {
    std::string algorithm;
    Assignment assignment;
    double benefit = 0.0;
    double cost = 0.0;
    double objective = 0.0;
    std::uint64_t queries = 0;
    double running_seconds = 0.0;
};

Outcome run_reggreedy(const Graph& graph, const std::vector<double>& alpha,
                      const std::vector<double>& costs, std::size_t budget) {
    Assignment assignment(graph.n, 0);
    ProductRevenueState state(graph, alpha);
    std::vector<Candidate> per_node(graph.n);
    std::uint64_t queries = 0;
    std::size_t support = 0;

    const auto start = std::chrono::steady_clock::now();
    while (support < budget) {
#pragma omp parallel for schedule(static)
        for (long long node_long = 0;
             node_long < static_cast<long long>(graph.n); ++node_long) {
            const Node node = static_cast<Node>(node_long);
            Candidate best_candidate;
            if (assignment[node] == 0) {
                for (std::size_t label = 0; label < kLabels; ++label) {
                    const double delta = state.marginal(node, label);
                    Candidate candidate{
                        true,
                        delta - kGreedyLambda * costs[node],
                        delta,
                        node,
                        static_cast<std::uint8_t>(label + 1)
                    };
                    if (better(candidate, best_candidate)) {
                        best_candidate = candidate;
                    }
                }
            }
            per_node[node] = best_candidate;
        }

        Candidate selected;
        std::uint64_t scanned = 0;
        for (Node node = 0; node < graph.n; ++node) {
            if (assignment[node] == 0) scanned += kLabels;
            if (better(per_node[node], selected)) selected = per_node[node];
        }
        queries += scanned;
        if (!selected.valid || selected.score <= 0.0) break;

        assignment[selected.node] = selected.label;
        state.assign(selected.node, selected.label - 1);
        ++support;
    }
    const auto stop = std::chrono::steady_clock::now();

    Outcome outcome;
    outcome.algorithm = "RegGreedy";
    outcome.assignment = std::move(assignment);
    outcome.benefit = state.value();
    outcome.cost = selected_cost(outcome.assignment, costs);
    outcome.objective = outcome.benefit - outcome.cost;
    outcome.queries = queries;
    outcome.running_seconds =
        std::chrono::duration<double>(stop - start).count();
    return outcome;
}

Outcome run_support_lazy(const Graph& graph, const std::vector<double>& alpha,
                         const std::vector<double>& costs,
                         std::size_t budget) {
    Assignment assignment(graph.n, 0);
    ProductRevenueState state(graph, alpha);
    std::priority_queue<SupportCandidate, std::vector<SupportCandidate>,
                        SupportLowerPriority> queue;
    std::uint64_t queries = 0;
    std::size_t support = 0;

    const auto start = std::chrono::steady_clock::now();
    for (Node node = 0; node < graph.n; ++node) {
        SupportCandidate best;
        best.node = node;
        best.updated_round = 0;
        for (std::size_t label = 0; label < kLabels; ++label) {
            const double delta = state.marginal(node, label);
            ++queries;
            const double score = delta - kGreedyLambda * costs[node];
            if (label == 0 || score > best.score) {
                best.score = score;
                best.delta = delta;
                best.label = static_cast<std::uint8_t>(label + 1);
            }
        }
        queue.push(best);
    }

    std::size_t round = 0;
    while (support < budget && !queue.empty()) {
        SupportCandidate candidate = queue.top();
        queue.pop();
        if (candidate.updated_round == round) {
            if (candidate.score <= 0.0) break;
            assignment[candidate.node] = candidate.label;
            state.assign(candidate.node, candidate.label - 1);
            ++support;
            ++round;
            continue;
        }

        SupportCandidate refreshed;
        refreshed.node = candidate.node;
        refreshed.updated_round = round;
        for (std::size_t label = 0; label < kLabels; ++label) {
            const double delta = state.marginal(candidate.node, label);
            ++queries;
            const double score = delta - kGreedyLambda * costs[candidate.node];
            if (label == 0 || score > refreshed.score) {
                refreshed.score = score;
                refreshed.delta = delta;
                refreshed.label = static_cast<std::uint8_t>(label + 1);
            }
        }
        queue.push(refreshed);
    }

    const auto stop = std::chrono::steady_clock::now();
    Outcome outcome;
    outcome.algorithm = "Lazy RegGreedy";
    outcome.assignment = std::move(assignment);
    outcome.benefit = state.value();
    outcome.cost = selected_cost(outcome.assignment, costs);
    outcome.objective = outcome.benefit - outcome.cost;
    outcome.queries = queries;
    outcome.running_seconds =
        std::chrono::duration<double>(stop - start).count();
    return outcome;
}

Outcome run_threshold_greedy(const Graph& graph,
                             const std::vector<double>& alpha,
                             const std::vector<double>& costs,
                             std::size_t budget) {
    Assignment assignment(graph.n, 0);
    ProductRevenueState state(graph, alpha);
    std::uint64_t queries = 0;
    std::size_t support = 0;

    const auto start = std::chrono::steady_clock::now();
    const double A = 1.0 / (1.0 - kThresholdEpsilon);
    double M = -std::numeric_limits<double>::infinity();
    for (Node node = 0; node < graph.n; ++node) {
        for (std::size_t label = 0; label < kLabels; ++label) {
            const double delta = state.marginal(node, label);
            ++queries;
            M = std::max(M, delta - kThresholdLambda * costs[node]);
        }
    }

    if (budget > 0 && M > 0.0) {
        const auto T = static_cast<std::size_t>(std::ceil(
            std::log(static_cast<double>(budget) / kThresholdEpsilon)
            / -std::log1p(-kThresholdEpsilon)));
        for (std::size_t r = 0; r <= T; ++r) {
            const double threshold = M * std::pow(1.0 - kThresholdEpsilon,
                                                  static_cast<double>(r));
            for (Node node = 0; node < graph.n && support < budget; ++node) {
                if (assignment[node] != 0) continue;
                for (std::size_t label = 0; label < kLabels; ++label) {
                    if (assignment[node] != 0) break;
                    const double delta = state.marginal(node, label);
                    ++queries;
                    if (delta - kThresholdLambda * costs[node] >= threshold) {
                        assignment[node] = static_cast<std::uint8_t>(label + 1);
                        state.assign(node, label);
                        ++support;
                    }
                }
            }
            if (support == budget) break;
            if (static_cast<double>(budget - support) * threshold
                <= (A - 1.0) * M) {
                break;
            }
        }
    }

    const auto stop = std::chrono::steady_clock::now();
    Outcome outcome;
    outcome.algorithm = "Threshold RegGreedy";
    outcome.assignment = std::move(assignment);
    outcome.benefit = state.value();
    outcome.cost = selected_cost(outcome.assignment, costs);
    outcome.objective = outcome.benefit - outcome.cost;
    outcome.queries = queries;
    outcome.running_seconds =
        std::chrono::duration<double>(stop - start).count();
    return outcome;
}

Outcome run_random(std::size_t budget, const std::vector<double>& costs,
                   const Graph& graph, const std::vector<double>& alpha,
                   std::uint64_t seed) {
    const auto start = std::chrono::steady_clock::now();
    std::mt19937_64 engine(seed);
    std::vector<Node> nodes(graph.n);
    std::iota(nodes.begin(), nodes.end(), static_cast<Node>(0));
    std::shuffle(nodes.begin(), nodes.end(), engine);
    std::uniform_int_distribution<int> labels(1, static_cast<int>(kLabels));

    Outcome outcome;
    outcome.algorithm = "Random";
    outcome.assignment.assign(graph.n, 0);
    for (std::size_t index = 0; index < budget; ++index) {
        outcome.assignment[nodes[index]] =
            static_cast<std::uint8_t>(labels(engine));
    }
    // The reported time is construction time only.  Objective evaluation is
    // performed after the timer stops, matching RegGreedy's state-maintained
    // construction metric and keeping the two methods comparable.
    const auto stop = std::chrono::steady_clock::now();
    outcome.benefit = evaluate_assignment(graph, alpha, outcome.assignment);
    outcome.cost = selected_cost(outcome.assignment, costs);
    outcome.objective = outcome.benefit - outcome.cost;
    outcome.queries = 0;
    outcome.running_seconds =
        std::chrono::duration<double>(stop - start).count();
    return outcome;
}

std::size_t support_size(const Assignment& assignment) {
    return static_cast<std::size_t>(std::count_if(
        assignment.begin(), assignment.end(),
        [](std::uint8_t label) { return label != 0; }));
}

std::size_t label_count(const Assignment& assignment, std::uint8_t label) {
    return static_cast<std::size_t>(std::count(
        assignment.begin(), assignment.end(), label));
}

std::string csv_escape(const std::string& value) {
    if (value.find_first_of(",\"\n\r") == std::string::npos) return value;
    std::string escaped = "\"";
    for (const char character : value) {
        if (character == '\"') escaped += "\"\"";
        else escaped += character;
    }
    escaped += '\"';
    return escaped;
}

void write_results(const Options& options, const Graph& graph,
                   std::size_t budget, std::uint64_t alpha_seed,
                   std::uint64_t cost_seed, double cost_scale,
                   const std::vector<Outcome>& outcomes) {
    const std::filesystem::path output_path(options.output);
    if (!output_path.parent_path().empty()) {
        std::filesystem::create_directories(output_path.parent_path());
    }
    std::ofstream output(options.output);
    if (!output) fail("cannot write output CSV: " + options.output);

    output << std::setprecision(17);
    output << "dataset,application,input,topology,n,m,k,budget_fraction,budget,"
           << "rho,lambda_greedy,replicate,run_seed,alpha_seed,cost_seed,"
           << "threads,alpha_min,alpha_max,cost_calibration_scale,algorithm,"
           << "threshold_epsilon,threshold_multiplier,"
           << "final_benefit,final_cost,final_objective,queries,running_seconds,"
           << "support,label_1,label_2,label_3\n";
    for (const Outcome& outcome : outcomes) {
        output << csv_escape(options.dataset) << ",k-product-revenue,"
               << csv_escape(options.input) << ",directed," << graph.n << ','
               << graph.m << ',' << kLabels << ',' << options.budget_fraction << ','
               << budget << ',' << options.rho << ',' << kGreedyLambda << ','
               << options.replicate << ',' << options.seed << ',' << alpha_seed
               << ',' << cost_seed << ',' << omp_get_max_threads() << ','
               << kAlphaMin << ',' << kAlphaMax << ',' << cost_scale << ','
               << outcome.algorithm << ',';
        if (outcome.algorithm == "Threshold RegGreedy") {
            output << kThresholdEpsilon << ',' << kThresholdLambda << ',';
        } else {
            output << ",,";
        }
        output << outcome.benefit << ','
               << outcome.cost << ',' << outcome.objective << ','
               << outcome.queries << ',' << outcome.running_seconds << ','
               << support_size(outcome.assignment) << ','
               << label_count(outcome.assignment, 1) << ','
               << label_count(outcome.assignment, 2) << ','
               << label_count(outcome.assignment, 3) << '\n';
    }
}

}  // namespace

int main(int argc, char** argv) {
    try {
        const Options options = parse_options(argc, argv);
        if (options.threads > 0) omp_set_num_threads(options.threads);
        omp_set_dynamic(0);

        const Graph graph = load_graph(options.input);
        const std::uint64_t dataset_hash = stable_string_hash(options.dataset);
        const std::uint64_t alpha_seed =
            derived_seed(options.alpha_seed_base, dataset_hash);
        const std::uint64_t cost_seed =
            derived_seed(options.cost_seed_base, dataset_hash);
        const std::uint64_t random_seed = derived_seed(
            options.seed,
            dataset_hash ^ static_cast<std::uint64_t>(options.replicate) ^
            0x6a09e667f3bcc909ULL);

        const std::vector<double> alpha = make_alpha(graph, alpha_seed);
        const std::vector<double> singletons = singleton_values(graph, alpha);
        const CostData cost_data = make_costs(
            graph, singletons, options.rho, cost_seed);
        const std::size_t budget = static_cast<std::size_t>(
            std::floor(options.budget_fraction * graph.n));

        std::cout << "[product-revenue] dataset=" << options.dataset
                  << " n=" << graph.n << " arcs=" << graph.m
                  << " k=" << kLabels << " budget=" << budget
                  << " rho=" << options.rho
                  << " alpha_seed=" << alpha_seed
                  << " cost_seed=" << cost_seed
                  << " threads=" << omp_get_max_threads() << std::endl;

        Outcome reggreedy = run_reggreedy(
            graph, alpha, cost_data.costs, budget);
        Outcome lazy = run_support_lazy(
            graph, alpha, cost_data.costs, budget);
        if (lazy.assignment != reggreedy.assignment) {
            fail("support-indexed Lazy RegGreedy disagrees with RegGreedy");
        }
        Outcome threshold = run_threshold_greedy(
            graph, alpha, cost_data.costs, budget);

        std::vector<Outcome> outcomes;
        if (options.supplemental_only) {
            outcomes.push_back(std::move(lazy));
            outcomes.push_back(std::move(threshold));
        } else {
            outcomes.push_back(std::move(reggreedy));
            outcomes.push_back(std::move(lazy));
            outcomes.push_back(std::move(threshold));
            outcomes.push_back(run_random(
                budget, cost_data.costs, graph, alpha, random_seed));
        }
        write_results(options, graph, budget, alpha_seed, cost_seed,
                      cost_data.scale, outcomes);
        std::cout << "[product-revenue] wrote " << options.output << std::endl;
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "error: " << error.what() << std::endl;
        return 2;
    }
}
