#include <algorithm>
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

constexpr std::size_t kTopics = 3;
constexpr double kThresholdEpsilon = 0.10;
constexpr double kThresholdLambda = 2.0 - kThresholdEpsilon;
using Node = std::uint32_t;
using Assignment = std::vector<std::uint8_t>;

struct Options {
    std::string dataset = "unspecified";
    std::string input;
    std::string output;
    std::string cost_cache;
    bool undirected = false;
    bool topology_set = false;
    bool prepare_costs = false;
    bool supplemental_only = false;
    double budget_fraction = 0.0;
    double lambda = 0.0;
    int replicate = 0;
    std::uint64_t seed = 42;
    std::uint64_t cost_seed_base = 20260907ULL;
    std::size_t mc_select = 100;
    std::size_t mc_eval = 1000;
    std::size_t mc_cost = 100;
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

std::size_t parse_positive_size(const std::string& text,
                                const std::string& option) {
    try {
        const auto value = std::stoull(text);
        if (value == 0) fail(option + " must be positive");
        return static_cast<std::size_t>(value);
    } catch (const std::exception&) {
        fail("invalid positive integer for " + option + ": " + text);
    }
}

int parse_nonnegative_int(const std::string& text, const std::string& option) {
    try {
        const int value = std::stoi(text);
        if (value < 0) fail(option + " must be nonnegative");
        return value;
    } catch (const std::exception&) {
        fail("invalid nonnegative integer for " + option + ": " + text);
    }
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

std::uint64_t parse_u64(const std::string& text, const std::string& option) {
    try {
        return std::stoull(text);
    } catch (const std::exception&) {
        fail("invalid unsigned integer for " + option + ": " + text);
    }
}

void print_usage(std::ostream& out) {
    out << "Usage: kic_regularized --input FILE (--directed|--undirected) "
        << "--budget-frac BETA --rho RHO --output FILE [options]\n"
        << "Options: --dataset NAME --replicate R --seed S --mc-select N "
        << "--mc-eval N --cost-seed S --mc-cost N --cost-cache FILE "
        << "[--prepare-costs] --threads N "
        << "[--supplemental-only] "
        << "(--lambda is a legacy alias for --rho)\n";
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
        } else if (option == "--cost-cache") {
            options.cost_cache = require_value(index, argc, argv, option);
        } else if (option == "--prepare-costs") {
            options.prepare_costs = true;
        } else if (option == "--supplemental-only") {
            options.supplemental_only = true;
        } else if (option == "--directed" || option == "--undirected") {
            if (options.topology_set) {
                fail("choose exactly one of --directed and --undirected");
            }
            options.topology_set = true;
            options.undirected = (option == "--undirected");
        } else if (option == "--budget-frac") {
            options.budget_fraction = parse_double(
                require_value(index, argc, argv, option), option
            );
        } else if (option == "--rho" || option == "--lambda") {
            options.lambda = parse_double(
                require_value(index, argc, argv, option), option
            );
        } else if (option == "--replicate") {
            options.replicate = parse_nonnegative_int(
                require_value(index, argc, argv, option), option
            );
        } else if (option == "--seed") {
            options.seed = parse_u64(require_value(index, argc, argv, option), option);
        } else if (option == "--cost-seed") {
            options.cost_seed_base = parse_u64(
                require_value(index, argc, argv, option), option
            );
        } else if (option == "--mc-select") {
            options.mc_select = parse_positive_size(
                require_value(index, argc, argv, option), option
            );
        } else if (option == "--mc-eval") {
            options.mc_eval = parse_positive_size(
                require_value(index, argc, argv, option), option
            );
        } else if (option == "--mc-cost") {
            options.mc_cost = parse_positive_size(
                require_value(index, argc, argv, option), option
            );
        } else if (option == "--threads") {
            options.threads = static_cast<int>(parse_positive_size(
                require_value(index, argc, argv, option), option
            ));
        } else {
            fail("unknown option: " + option);
        }
    }

    if (options.input.empty()) fail("--input is required");
    if (!options.topology_set) fail("choose --directed or --undirected");
    if (!options.prepare_costs && options.output.empty()) {
        fail("--output is required unless --prepare-costs is used");
    }
    if (options.prepare_costs && options.cost_cache.empty()) {
        fail("--prepare-costs requires --cost-cache");
    }
    if (!options.prepare_costs &&
        !(options.budget_fraction > 0.0 && options.budget_fraction <= 1.0)) {
        fail("--budget-frac must be in (0, 1]");
    }
    if (options.lambda < 0.0) fail("--lambda must be nonnegative");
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

std::uint64_t cost_instance_seed(const Options& options) {
    std::ostringstream context;
    context << options.dataset << '\x1f' << std::setprecision(17) << options.lambda;
    return derived_seed(options.cost_seed_base, stable_string_hash(context.str()));
}

struct Arc {
    Node dst = 0;
    double probability = 0.0;
    std::uint64_t id = 0;
};

struct Graph {
    std::size_t n = 0;
    std::size_t m = 0;
    std::vector<std::vector<Arc>> out;
};

std::uint64_t pair_key(Node source, Node target) {
    return (static_cast<std::uint64_t>(source) << 32U) |
           static_cast<std::uint64_t>(target);
}

Graph load_graph(const std::string& path, bool undirected) {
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
        const std::uint64_t key = pair_key(source, target);
        if (seen_arcs.insert(key).second) arcs.emplace_back(source, target);
    };

    std::size_t line_number = 0;
    while (std::getline(input, line)) {
        ++line_number;
        const auto first = line.find_first_not_of(" \t\r\n");
        if (first == std::string::npos || line[first] == '#' || line[first] == '%') {
            continue;
        }
        if (line.compare(first, 2, "//") == 0) continue;

        std::istringstream parser(line.substr(first));
        long long source_raw = -1;
        long long target_raw = -1;
        if (!(parser >> source_raw >> target_raw)) {
            fail("cannot parse an edge at line " + std::to_string(line_number) +
                 " of " + path);
        }
        if (source_raw < 0 || target_raw < 0) {
            fail("negative node identifier at line " + std::to_string(line_number));
        }
        const Node source = get_node(static_cast<std::uint64_t>(source_raw));
        const Node target = get_node(static_cast<std::uint64_t>(target_raw));
        add_arc(source, target);
        if (undirected) add_arc(target, source);
    }
    if (arcs.empty()) fail("input graph contains no retained arcs: " + path);

    Graph graph;
    graph.n = remap.size();
    graph.m = arcs.size();
    graph.out.assign(graph.n, {});
    std::vector<std::size_t> indegree(graph.n, 0);
    for (const auto& arc : arcs) ++indegree[arc.second];

    for (std::size_t id = 0; id < arcs.size(); ++id) {
        const Node source = arcs[id].first;
        const Node target = arcs[id].second;
        const double probability = 1.0 / static_cast<double>(indegree[target]);
        graph.out[source].push_back(Arc{target, probability, id});
    }
    return graph;
}

bool live_arc(std::uint64_t seed, std::size_t world, std::size_t topic,
              std::uint64_t arc_id, double probability) {
    std::uint64_t hash = seed;
    hash ^= splitmix64(static_cast<std::uint64_t>(world) + 0x243f6a8885a308d3ULL);
    hash ^= splitmix64(static_cast<std::uint64_t>(topic) + 0x13198a2e03707344ULL);
    hash ^= splitmix64(arc_id + 0xa4093822299f31d0ULL);
    return unit_interval(splitmix64(hash)) < probability;
}

struct LiveCSR {
    std::vector<std::uint32_t> offsets;
    std::vector<Node> destinations;
};

class LiveWorlds {
public:
    LiveWorlds(const Graph& graph, std::size_t worlds, std::uint64_t seed)
        : graph_(graph), worlds_(worlds), seed_(seed), samples_(worlds * kTopics) {
        if (worlds_ == 0) fail("a live-world collection needs at least one world");

#pragma omp parallel for schedule(static)
        for (long long world_long = 0;
             world_long < static_cast<long long>(worlds_);
             ++world_long) {
            const std::size_t world = static_cast<std::size_t>(world_long);
            for (std::size_t topic = 0; topic < kTopics; ++topic) {
                LiveCSR& live = samples_[world * kTopics + topic];
                live.offsets.assign(graph_.n + 1, 0);
                live.destinations.clear();
                live.destinations.reserve(graph_.n);
                for (std::size_t source = 0; source < graph_.n; ++source) {
                    for (const Arc& arc : graph_.out[source]) {
                        if (live_arc(seed_, world, topic, arc.id, arc.probability)) {
                            live.destinations.push_back(arc.dst);
                        }
                    }
                    live.offsets[source + 1] =
                        static_cast<std::uint32_t>(live.destinations.size());
                }
            }
        }
    }

    std::size_t worlds() const { return worlds_; }
    const LiveCSR& sample(std::size_t world, std::size_t topic) const {
        return samples_[world * kTopics + topic];
    }

private:
    const Graph& graph_;
    std::size_t worlds_;
    std::uint64_t seed_;
    std::vector<LiveCSR> samples_;
};

void next_stamp(std::uint32_t& stamp, std::vector<std::uint32_t>& marks) {
    ++stamp;
    if (stamp == 0) {
        std::fill(marks.begin(), marks.end(), 0);
        stamp = 1;
    }
}

class SpreadOracle {
public:
    SpreadOracle(const Graph& graph, const LiveWorlds& worlds)
        : graph_(graph), worlds_(worlds) {}

    double evaluate(const Assignment& assignment) {
        if (assignment.size() != graph_.n) fail("assignment has the wrong size");
        ++calls_;

        std::vector<std::vector<Node>> seeds(kTopics);
        for (Node node = 0; node < graph_.n; ++node) {
            const std::uint8_t label = assignment[node];
            if (label >= 1 && label <= kTopics) {
                seeds[label - 1].push_back(node);
            } else if (label > kTopics) {
                fail("assignment contains a label outside {0,1,2,3}");
            }
        }

        double total_spread = 0.0;
#pragma omp parallel reduction(+:total_spread)
        {
            std::vector<std::uint32_t> seen_topic(graph_.n, 0);
            std::vector<std::uint32_t> seen_union(graph_.n, 0);
            std::uint32_t topic_stamp = 0;
            std::uint32_t union_stamp = 0;
            std::vector<Node> frontier;
            std::vector<Node> next;
            frontier.reserve(graph_.n);
            next.reserve(graph_.n);

#pragma omp for schedule(static)
            for (long long world_long = 0;
                 world_long < static_cast<long long>(worlds_.worlds());
                 ++world_long) {
                const std::size_t world = static_cast<std::size_t>(world_long);
                next_stamp(union_stamp, seen_union);
                std::size_t union_count = 0;

                for (std::size_t topic = 0; topic < kTopics; ++topic) {
                    next_stamp(topic_stamp, seen_topic);
                    frontier.clear();
                    for (const Node seed : seeds[topic]) {
                        if (seen_topic[seed] == topic_stamp) continue;
                        seen_topic[seed] = topic_stamp;
                        frontier.push_back(seed);
                        if (seen_union[seed] != union_stamp) {
                            seen_union[seed] = union_stamp;
                            ++union_count;
                        }
                    }

                    const LiveCSR& live = worlds_.sample(world, topic);
                    while (!frontier.empty()) {
                        next.clear();
                        for (const Node source : frontier) {
                            const std::uint32_t begin = live.offsets[source];
                            const std::uint32_t end = live.offsets[source + 1];
                            for (std::uint32_t position = begin; position < end;
                                 ++position) {
                                const Node target = live.destinations[position];
                                if (seen_topic[target] == topic_stamp) continue;
                                seen_topic[target] = topic_stamp;
                                next.push_back(target);
                                if (seen_union[target] != union_stamp) {
                                    seen_union[target] = union_stamp;
                                    ++union_count;
                                }
                            }
                        }
                        frontier.swap(next);
                    }
                }
                total_spread += static_cast<double>(union_count);
            }
        }
        return total_spread / static_cast<double>(worlds_.worlds());
    }

    std::uint64_t calls() const { return calls_; }

private:
    const Graph& graph_;
    const LiveWorlds& worlds_;
    std::uint64_t calls_ = 0;
};

double selected_cost(const Assignment& assignment, const std::vector<double>& costs) {
    double total = 0.0;
    for (std::size_t node = 0; node < assignment.size(); ++node) {
        if (assignment[node] != 0) total += costs[node];
    }
    return total;
}

struct CostCalibration {
    std::vector<double> costs;
    double scale = 0.0;
    std::uint64_t queries = 0;
    bool loaded_from_cache = false;
};

std::vector<double> evaluate_singletons(const Graph& graph, SpreadOracle& oracle) {
    std::vector<double> benefits(graph.n * kTopics, 0.0);
    Assignment singleton(graph.n, 0);

    for (Node node = 0; node < graph.n; ++node) {
        for (std::size_t topic = 0; topic < kTopics; ++topic) {
            singleton[node] = static_cast<std::uint8_t>(topic + 1);
            benefits[node * kTopics + topic] = oracle.evaluate(singleton);
            singleton[node] = 0;
        }
    }
    return benefits;
}

CostCalibration calibrate_costs(const Graph& graph,
                                const std::vector<double>& singleton_benefits,
                                double lambda, std::uint64_t cost_seed,
                                std::uint64_t queries) {
    if (singleton_benefits.size() != graph.n * kTopics) {
        fail("cost calibration received the wrong number of singleton values");
    }
    CostCalibration calibration;
    calibration.queries = queries;

    std::vector<double> best_singletons(graph.n, 0.0);
    for (Node node = 0; node < graph.n; ++node) {
        double best = 0.0;
        for (std::size_t topic = 0; topic < kTopics; ++topic) {
            best = std::max(best, singleton_benefits[node * kTopics + topic]);
        }
        best_singletons[node] = best;
    }
    std::sort(best_singletons.begin(), best_singletons.end());
    const std::size_t middle = best_singletons.size() / 2;
    calibration.scale = best_singletons[middle];
    if (best_singletons.size() % 2 == 0) {
        calibration.scale = 0.5 * (best_singletons[middle - 1] +
                                   best_singletons[middle]);
    }
    if (!(calibration.scale > 0.0)) fail("singleton calibration scale is not positive");

    calibration.costs.resize(graph.n);
    for (Node node = 0; node < graph.n; ++node) {
        const double weight = 0.5 + unit_interval(derived_seed(
            cost_seed, static_cast<std::uint64_t>(node) + 0x517cc1b727220a95ULL
        ));
        calibration.costs[node] = lambda * calibration.scale * weight;
    }
    return calibration;
}

void write_cost_cache(const std::string& path, const Graph& graph,
                      double lambda, std::uint64_t cost_seed,
                      std::uint64_t cost_world_seed, std::size_t mc_cost,
                      const CostCalibration& calibration) {
    if (calibration.costs.size() != graph.n) {
        fail("cannot write an incomplete cost cache");
    }
    const std::filesystem::path cache_path(path);
    if (!cache_path.parent_path().empty()) {
        std::filesystem::create_directories(cache_path.parent_path());
    }
    std::ofstream output(path);
    if (!output) fail("cannot write cost cache: " + path);
    output << std::setprecision(17)
           << "KIC_COST_CACHE_V1\n"
           << "n " << graph.n << '\n'
           << "lambda " << lambda << '\n'
           << "cost_seed " << cost_seed << '\n'
           << "cost_world_seed " << cost_world_seed << '\n'
           << "mc_cost " << mc_cost << '\n'
           << "queries " << calibration.queries << '\n'
           << "scale " << calibration.scale << '\n'
           << "costs\n";
    for (std::size_t node = 0; node < graph.n; ++node) {
        output << node << ' ' << calibration.costs[node] << '\n';
    }
    if (!output) fail("failed while writing cost cache: " + path);
}

template <typename T>
void expect_cache_field(std::istream& input, const std::string& expected,
                        T& value, const std::string& path) {
    std::string name;
    if (!(input >> name >> value) || name != expected) {
        fail("malformed cost cache " + path + ": expected " + expected);
    }
}

CostCalibration load_cost_cache(const std::string& path, const Graph& graph,
                                double lambda, std::uint64_t cost_seed,
                                std::uint64_t cost_world_seed,
                                std::size_t mc_cost) {
    std::ifstream input(path);
    if (!input) fail("cannot open cost cache: " + path);
    std::string magic;
    if (!(input >> magic) || magic != "KIC_COST_CACHE_V1") {
        fail("unrecognized cost cache: " + path);
    }
    std::size_t cached_n = 0;
    double cached_lambda = 0.0;
    std::uint64_t cached_cost_seed = 0;
    std::uint64_t cached_world_seed = 0;
    std::size_t cached_mc_cost = 0;
    CostCalibration calibration;
    expect_cache_field(input, "n", cached_n, path);
    expect_cache_field(input, "lambda", cached_lambda, path);
    expect_cache_field(input, "cost_seed", cached_cost_seed, path);
    expect_cache_field(input, "cost_world_seed", cached_world_seed, path);
    expect_cache_field(input, "mc_cost", cached_mc_cost, path);
    expect_cache_field(input, "queries", calibration.queries, path);
    expect_cache_field(input, "scale", calibration.scale, path);

    std::string costs_marker;
    if (!(input >> costs_marker) || costs_marker != "costs") {
        fail("malformed cost cache " + path + ": expected costs");
    }
    if (cached_n != graph.n || cached_lambda != lambda ||
        cached_cost_seed != cost_seed || cached_world_seed != cost_world_seed ||
        cached_mc_cost != mc_cost) {
        fail("cost cache metadata does not match this experiment: " + path);
    }
    calibration.costs.resize(graph.n);
    for (std::size_t node = 0; node < graph.n; ++node) {
        std::size_t cached_node = 0;
        if (!(input >> cached_node >> calibration.costs[node]) || cached_node != node) {
            fail("malformed cost vector in cache: " + path);
        }
    }
    calibration.loaded_from_cache = true;
    return calibration;
}

struct QueueEntry {
    double score = 0.0;
    double new_value = 0.0;
    Node node = 0;
    std::uint8_t label = 0;
    std::size_t updated_round = 0;
};

struct LowerPriority {
    bool operator()(const QueueEntry& left, const QueueEntry& right) const {
        if (left.score != right.score) return left.score < right.score;
        if (left.node != right.node) return left.node > right.node;
        return left.label > right.label;
    }
};

struct SupportLowerPriority {
    bool operator()(const QueueEntry& left, const QueueEntry& right) const {
        if (left.score != right.score) return left.score < right.score;
        if (left.updated_round != right.updated_round) {
            return left.updated_round > right.updated_round;
        }
        if (left.node != right.node) return left.node > right.node;
        return left.label > right.label;
    }
};

struct Outcome {
    std::string algorithm;
    Assignment assignment;
    double cost = 0.0;
    std::uint64_t queries = 0;
    double running_seconds = 0.0;
};

Outcome run_lazy_greedy(const std::string& name, double cost_multiplier,
                        std::size_t budget,
                        const std::vector<double>& initial_benefits,
                        const std::vector<double>& costs,
                        SpreadOracle& oracle) {
    const std::size_t n = costs.size();
    if (initial_benefits.size() != n * kTopics) {
        fail("selection initialization has the wrong number of singleton values");
    }
    Assignment assignment(n, 0);
    const auto start = std::chrono::steady_clock::now();
    const std::uint64_t calls_before = oracle.calls();
    std::priority_queue<QueueEntry, std::vector<QueueEntry>, LowerPriority> queue;
    for (Node node = 0; node < n; ++node) {
        for (std::size_t topic = 0; topic < kTopics; ++topic) {
            const double value = initial_benefits[node * kTopics + topic];
            queue.push(QueueEntry{
                value - cost_multiplier * costs[node],
                value,
                node,
                static_cast<std::uint8_t>(topic + 1),
                0
            });
        }
    }

    double current_value = 0.0;
    std::size_t support = 0;
    std::size_t round = 0;

    while (support < budget && !queue.empty()) {
        QueueEntry entry = queue.top();
        queue.pop();
        if (assignment[entry.node] != 0) continue;

        if (entry.updated_round == round) {
            if (entry.score <= 0.0) break;
            assignment[entry.node] = entry.label;
            current_value = entry.new_value;
            ++support;
            ++round;
            continue;
        }

        assignment[entry.node] = entry.label;
        const double new_value = oracle.evaluate(assignment);
        assignment[entry.node] = 0;
        const double marginal = new_value - current_value;
        queue.push(QueueEntry{
            marginal - cost_multiplier * costs[entry.node],
            new_value,
            entry.node,
            entry.label,
            round
        });
    }

    const auto stop = std::chrono::steady_clock::now();
    Outcome outcome;
    outcome.algorithm = name;
    outcome.assignment = std::move(assignment);
    outcome.cost = selected_cost(outcome.assignment, costs);
    outcome.queries = oracle.calls() - calls_before;
    outcome.running_seconds =
        std::chrono::duration<double>(stop - start).count();
    return outcome;
}

Outcome run_support_lazy_greedy(
    std::size_t budget, const std::vector<double>& initial_benefits,
    const std::vector<double>& costs, SpreadOracle& oracle) {
    const std::size_t n = costs.size();
    if (initial_benefits.size() != n * kTopics) {
        fail("selection initialization has the wrong number of singleton values");
    }

    Assignment assignment(n, 0);
    const auto start = std::chrono::steady_clock::now();
    const std::uint64_t calls_before = oracle.calls();
    std::priority_queue<QueueEntry, std::vector<QueueEntry>, SupportLowerPriority> queue;
    for (Node node = 0; node < n; ++node) {
        std::uint8_t best_label = 1;
        double best_value = initial_benefits[node * kTopics];
        double best_score = best_value - 2.0 * costs[node];
        for (std::size_t topic = 1; topic < kTopics; ++topic) {
            const double value = initial_benefits[node * kTopics + topic];
            const double score = value - 2.0 * costs[node];
            if (score > best_score) {
                best_score = score;
                best_value = value;
                best_label = static_cast<std::uint8_t>(topic + 1);
            }
        }
        queue.push(QueueEntry{best_score, best_value, node, best_label, 0});
    }

    double current_value = 0.0;
    std::size_t support = 0;
    std::size_t round = 0;

    while (support < budget && !queue.empty()) {
        QueueEntry entry = queue.top();
        queue.pop();
        if (entry.updated_round == round) {
            if (entry.score <= 0.0) break;
            assignment[entry.node] = entry.label;
            current_value = entry.new_value;
            ++support;
            ++round;
            continue;
        }

        double best_score = -std::numeric_limits<double>::infinity();
        double best_value = 0.0;
        std::uint8_t best_label = 1;
        for (std::size_t topic = 0; topic < kTopics; ++topic) {
            const std::uint8_t label = static_cast<std::uint8_t>(topic + 1);
            assignment[entry.node] = label;
            const double value = oracle.evaluate(assignment);
            assignment[entry.node] = 0;
            const double score = value - current_value - 2.0 * costs[entry.node];
            if (score > best_score) {
                best_score = score;
                best_value = value;
                best_label = label;
            }
        }
        queue.push(QueueEntry{best_score, best_value, entry.node, best_label, round});
    }

    const auto stop = std::chrono::steady_clock::now();
    Outcome outcome;
    outcome.algorithm = "Lazy RegGreedy";
    outcome.assignment = std::move(assignment);
    outcome.cost = selected_cost(outcome.assignment, costs);
    outcome.queries = oracle.calls() - calls_before;
    outcome.running_seconds =
        std::chrono::duration<double>(stop - start).count();
    return outcome;
}

Outcome run_threshold_greedy(std::size_t budget,
                             const std::vector<double>& initial_benefits,
                             const std::vector<double>& costs,
                             SpreadOracle& oracle) {
    const std::size_t n = costs.size();
    if (initial_benefits.size() != n * kTopics) {
        fail("selection initialization has the wrong number of singleton values");
    }

    const auto start = std::chrono::steady_clock::now();
    const std::uint64_t calls_before = oracle.calls();
    const double A = 1.0 / (1.0 - kThresholdEpsilon);
    double M = -std::numeric_limits<double>::infinity();
    for (Node node = 0; node < n; ++node) {
        for (std::size_t topic = 0; topic < kTopics; ++topic) {
            M = std::max(M, initial_benefits[node * kTopics + topic]
                            - kThresholdLambda * costs[node]);
        }
    }

    Assignment assignment(n, 0);
    double current_value = 0.0;
    std::size_t support = 0;
    if (budget > 0 && M > 0.0) {
        const auto T = static_cast<std::size_t>(std::ceil(
            std::log(static_cast<double>(budget) / kThresholdEpsilon)
            / -std::log1p(-kThresholdEpsilon)));
        for (std::size_t r = 0; r <= T; ++r) {
            const double threshold = M * std::pow(1.0 - kThresholdEpsilon,
                                                  static_cast<double>(r));
            for (Node node = 0; node < n && support < budget; ++node) {
                if (assignment[node] != 0) continue;
                for (std::size_t topic = 0; topic < kTopics; ++topic) {
                    if (assignment[node] != 0) break;
                    const std::uint8_t label = static_cast<std::uint8_t>(topic + 1);
                    assignment[node] = label;
                    const double value = oracle.evaluate(assignment);
                    assignment[node] = 0;
                    const double score = value - current_value
                                         - kThresholdLambda * costs[node];
                    if (score >= threshold) {
                        assignment[node] = label;
                        current_value = value;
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
    outcome.cost = selected_cost(outcome.assignment, costs);
    outcome.queries = oracle.calls() - calls_before;
    outcome.running_seconds =
        std::chrono::duration<double>(stop - start).count();
    return outcome;
}

Outcome run_random(std::size_t budget, const std::vector<double>& costs,
                   std::uint64_t random_seed) {
    const auto start = std::chrono::steady_clock::now();
    std::mt19937_64 engine(random_seed);
    std::vector<Node> nodes(costs.size());
    std::iota(nodes.begin(), nodes.end(), static_cast<Node>(0));
    std::shuffle(nodes.begin(), nodes.end(), engine);

    Outcome outcome;
    outcome.algorithm = "Random";
    outcome.assignment.assign(costs.size(), 0);
    std::uniform_int_distribution<int> label_distribution(1, static_cast<int>(kTopics));
    for (std::size_t index = 0; index < budget; ++index) {
        outcome.assignment[nodes[index]] =
            static_cast<std::uint8_t>(label_distribution(engine));
    }
    outcome.cost = selected_cost(outcome.assignment, costs);
    outcome.queries = 0;
    const auto stop = std::chrono::steady_clock::now();
    outcome.running_seconds =
        std::chrono::duration<double>(stop - start).count();
    return outcome;
}

std::size_t support_size(const Assignment& assignment) {
    return static_cast<std::size_t>(std::count_if(
        assignment.begin(), assignment.end(),
        [](std::uint8_t label) { return label != 0; }
    ));
}

std::size_t label_count(const Assignment& assignment, std::uint8_t label) {
    return static_cast<std::size_t>(std::count(
        assignment.begin(), assignment.end(), label
    ));
}

std::string csv_escape(const std::string& value) {
    if (value.find_first_of(",\"\n\r") == std::string::npos) return value;
    std::string escaped = "\"";
    for (const char character : value) {
        if (character == '\"') escaped += "\"\"";
        else escaped += character;
    }
    escaped += "\"";
    return escaped;
}

void write_results(const Options& options, const Graph& graph, std::size_t budget,
                   std::uint64_t selection_seed, std::uint64_t evaluation_seed,
                   std::uint64_t cost_seed, std::uint64_t cost_world_seed,
                   const CostCalibration& calibration,
                   const std::vector<Outcome>& outcomes,
                   SpreadOracle& evaluation_oracle) {
    const std::filesystem::path output_path(options.output);
    if (!output_path.parent_path().empty()) {
        std::filesystem::create_directories(output_path.parent_path());
    }
    std::ofstream output(options.output);
    if (!output) fail("cannot write output CSV: " + options.output);

    output << std::setprecision(17);
    output << "dataset,input,topology,n,m,k,budget_fraction,budget,lambda,replicate,"
           << "run_seed,cost_seed_base,selection_world_seed,evaluation_world_seed,"
           << "cost_seed,cost_world_seed,mc_select,mc_eval,mc_cost,threads,"
           << "cost_cache_loaded,cost_calibration_scale,"
           << "algorithm,threshold_epsilon,threshold_multiplier,"
           << "final_benefit,final_cost,final_objective,queries,"
           << "running_seconds,support,label_1,label_2,label_3\n";

    for (const Outcome& outcome : outcomes) {
        const double final_benefit = evaluation_oracle.evaluate(outcome.assignment);
        const double final_cost = selected_cost(outcome.assignment, calibration.costs);

        output << csv_escape(options.dataset) << ','
               << csv_escape(options.input) << ','
               << (options.undirected ? "undirected-expanded" : "directed") << ','
               << graph.n << ',' << graph.m << ',' << kTopics << ','
               << options.budget_fraction << ',' << budget << ',' << options.lambda << ','
               << options.replicate << ',' << options.seed << ',' << options.cost_seed_base << ','
               << selection_seed << ',' << evaluation_seed << ',' << cost_seed << ','
               << cost_world_seed << ',' << options.mc_select << ',' << options.mc_eval << ','
               << options.mc_cost << ',' << omp_get_max_threads() << ','
               << (calibration.loaded_from_cache ? 1 : 0) << ','
               << calibration.scale << ','
               << outcome.algorithm << ',';
        if (outcome.algorithm == "Threshold RegGreedy") {
            output << kThresholdEpsilon << ',' << kThresholdLambda << ',';
        } else {
            output << ",,";
        }
        output
               << final_benefit << ',' << final_cost << ',' << final_benefit - final_cost << ','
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

        const Graph graph = load_graph(options.input, options.undirected);
        const std::uint64_t selection_seed = derived_seed(
            options.seed, static_cast<std::uint64_t>(options.replicate) ^ 0x8f3f73b5cf1c9ad1ULL
        );
        const std::uint64_t evaluation_seed = derived_seed(
            options.seed, static_cast<std::uint64_t>(options.replicate) ^ 0x0b7a3e6d4c12f895ULL
        );
        const std::uint64_t cost_seed = cost_instance_seed(options);
        const std::uint64_t cost_world_seed = derived_seed(
            cost_seed, 0xf1ea5eed12345679ULL
        );
        const std::uint64_t random_seed = derived_seed(
            options.seed, static_cast<std::uint64_t>(options.replicate) ^ 0x6a09e667f3bcc909ULL
        );

        CostCalibration calibration;
        if (options.prepare_costs || options.cost_cache.empty()) {
            const auto cost_start = std::chrono::steady_clock::now();
            const LiveWorlds cost_worlds(graph, options.mc_cost, cost_world_seed);
            SpreadOracle cost_oracle(graph, cost_worlds);
            const std::vector<double> cost_singletons = evaluate_singletons(
                graph, cost_oracle
            );
            calibration = calibrate_costs(
                graph, cost_singletons, options.lambda, cost_seed, cost_oracle.calls()
            );
            const auto cost_stop = std::chrono::steady_clock::now();
            std::cout << "[kic] cost calibration seconds="
                      << std::chrono::duration<double>(cost_stop - cost_start).count()
                      << " scale=" << calibration.scale
                      << " queries=" << calibration.queries << std::endl;
        } else {
            calibration = load_cost_cache(
                options.cost_cache, graph, options.lambda, cost_seed, cost_world_seed,
                options.mc_cost
            );
            std::cout << "[kic] loaded cost cache=" << options.cost_cache
                      << " scale=" << calibration.scale
                      << " queries=" << calibration.queries << std::endl;
        }

        if (options.prepare_costs) {
            write_cost_cache(
                options.cost_cache, graph, options.lambda, cost_seed, cost_world_seed,
                options.mc_cost, calibration
            );
            std::cout << "[kic] wrote cost cache=" << options.cost_cache << std::endl;
            return 0;
        }

        const std::size_t budget = static_cast<std::size_t>(
            std::floor(options.budget_fraction * graph.n)
        );

        std::cout << "[kic] dataset=" << options.dataset
                  << " n=" << graph.n
                  << " arcs=" << graph.m
                  << " topology=" << (options.undirected ? "undirected-expanded" : "directed")
                  << " k=" << kTopics
                  << " budget=" << budget
                  << " mc_select=" << options.mc_select
                  << " mc_eval=" << options.mc_eval
                  << " mc_cost=" << options.mc_cost
                  << " threads=" << omp_get_max_threads()
                  << std::endl;

        const auto world_start = std::chrono::steady_clock::now();
        const LiveWorlds selection_worlds(graph, options.mc_select, selection_seed);
        const LiveWorlds evaluation_worlds(graph, options.mc_eval, evaluation_seed);
        const auto world_stop = std::chrono::steady_clock::now();
        std::cout << "[kic] live-world build seconds="
                  << std::chrono::duration<double>(world_stop - world_start).count()
                  << std::endl;

        SpreadOracle selection_oracle(graph, selection_worlds);
        const auto reg_start = std::chrono::steady_clock::now();
        const std::vector<double> selection_singletons = evaluate_singletons(
            graph, selection_oracle
        );
        const std::uint64_t selection_initialization_queries = selection_oracle.calls();
        const auto reg_init_stop = std::chrono::steady_clock::now();

        std::vector<Outcome> outcomes;
        Outcome reggreedy = run_lazy_greedy(
            "RegGreedy", 2.0, budget, selection_singletons, calibration.costs,
            selection_oracle
        );
        reggreedy.queries += selection_initialization_queries;
        reggreedy.running_seconds += std::chrono::duration<double>(
            reg_init_stop - reg_start
        ).count();

        const auto lazy_init_start = std::chrono::steady_clock::now();
        const std::uint64_t lazy_calls_before = selection_oracle.calls();
        const std::vector<double> lazy_singletons = evaluate_singletons(
            graph, selection_oracle
        );
        const std::uint64_t lazy_initialization_queries =
            selection_oracle.calls() - lazy_calls_before;
        const auto lazy_init_stop = std::chrono::steady_clock::now();
        Outcome lazy = run_support_lazy_greedy(
            budget, lazy_singletons, calibration.costs, selection_oracle
        );
        lazy.queries += lazy_initialization_queries;
        lazy.running_seconds += std::chrono::duration<double>(
            lazy_init_stop - lazy_init_start
        ).count();
        if (lazy.assignment != reggreedy.assignment) {
            fail("support-indexed Lazy RegGreedy disagrees with RegGreedy");
        }

        const auto threshold_init_start = std::chrono::steady_clock::now();
        const std::uint64_t threshold_calls_before = selection_oracle.calls();
        const std::vector<double> threshold_singletons = evaluate_singletons(
            graph, selection_oracle
        );
        const std::uint64_t threshold_initialization_queries =
            selection_oracle.calls() - threshold_calls_before;
        const auto threshold_init_stop = std::chrono::steady_clock::now();
        Outcome threshold = run_threshold_greedy(
            budget, threshold_singletons, calibration.costs, selection_oracle
        );
        threshold.queries += threshold_initialization_queries;
        threshold.running_seconds += std::chrono::duration<double>(
            threshold_init_stop - threshold_init_start
        ).count();

        if (options.supplemental_only) {
            outcomes.push_back(std::move(lazy));
            outcomes.push_back(std::move(threshold));
        } else {
            outcomes.push_back(std::move(reggreedy));
            outcomes.push_back(std::move(lazy));
            outcomes.push_back(std::move(threshold));
            outcomes.push_back(run_random(budget, calibration.costs, random_seed));
        }

        SpreadOracle evaluation_oracle(graph, evaluation_worlds);
        write_results(
            options, graph, budget, selection_seed, evaluation_seed, cost_seed,
            cost_world_seed, calibration,
            outcomes, evaluation_oracle
        );
        std::cout << "[kic] wrote " << options.output << std::endl;
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "error: " << error.what() << std::endl;
        return 2;
    }
}
