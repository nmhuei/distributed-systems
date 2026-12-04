#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iomanip>
#include <iostream>
#include <map>
#include <set>
#include <string>
#include <thread>
#include <vector>

using namespace std;
namespace fs = filesystem;

constexpr uint64_t MIN_SPLIT = 64 * 1024;
constexpr size_t COMBINE_BATCH = 4096;
struct Config { int workers = 0; bool debug = false; };
struct Split { string path; uint64_t begin = 0, end = 0; };
using GroupMap = map<string, vector<string>>;

static bool parse_args(int argc, char** argv, Config& cfg, vector<string>& files) {
    bool done = false;
    for (int i = 1; i < argc; i++) {
        string a = argv[i];
        if (!done && a == "--") done = true;
        else if (!done && a == "-d") cfg.debug = true;
        else if (!done && a == "-j") {
            if (++i >= argc) return false;
            try {
                size_t p = 0;
                int n = stoi(argv[i], &p);
                if (p != string(argv[i]).size() || n < 1) return false;
                cfg.workers = n;
            } catch (...) { return false; }
        } else if (!done && !a.empty() && a[0] == '-') return false;
        else files.push_back(a);
    }
    if (files.empty()) return false;
    if (cfg.workers == 0) {
        unsigned hw = thread::hardware_concurrency();
        cfg.workers = clamp<int>(hw ? int(hw) : 2, 1, 8);
    }
    return true;
}

static bool make_splits(const vector<string>& files, int workers, vector<Split>& splits) {
    size_t per = (size_t(workers) + files.size() - 1) / files.size();
    for (const auto& path : files) {
        error_code ec;
        if (!fs::is_regular_file(fs::status(path, ec))) {
            cerr << "Cannot open " << path << '\n'; return false;
        }
        uint64_t sz = fs::file_size(path, ec);
        if (ec) { cerr << "Cannot stat " << path << '\n'; return false; }
        size_t parts = (per > 1 && sz >= MIN_SPLIT)
            ? min<size_t>(per, size_t(sz / MIN_SPLIT)) : 1;
        if (sz == 0 || parts <= 1) {
            splits.push_back({path, 0, sz});
        } else for (size_t i = 0; i < parts; i++) {
            uint64_t b = sz * i / parts, e = sz * (i + 1) / parts;
            splits.push_back({path, b, e});
        }
    }
    return true;
}

static vector<string> keep_longest(const vector<string>& paths) {
    if (paths.empty()) return {};
    size_t longest = max_element(paths.begin(), paths.end(),
        [](const string& a, const string& b) { return a.size() < b.size(); })->size();
    set<string> best;
    for (const auto& p : paths) if (p.size() == longest) best.insert(p);
    return {best.begin(), best.end()};
}

template <class Emit>
static void mapper(const string& line, Emit emit) {
    if (!line.empty() && line[0] == '/') emit("max", line);
}

static vector<string> combiner(const string&, const vector<string>& vals) {
    return keep_longest(vals);
}

template <class EmitOut>
static void reducer(const string&, const vector<string>& vals, EmitOut emit_out) {
    for (const auto& p : keep_longest(vals)) emit_out(to_string(p.size()) + '\t' + p);
}

static bool run_mapreduce(const vector<string>& files, const Config& cfg) {
    auto t0 = chrono::steady_clock::now();
    vector<Split> splits;
    if (!make_splits(files, cfg.workers, splits)) return false;
    int nw = min<int>(cfg.workers, int(splits.size())), np = max(1, cfg.workers);
    if (cfg.debug)
        cerr << "[MR] files=" << files.size() << ", splits=" << splits.size()
             << ", workers=" << cfg.workers << '\n';

    vector<GroupMap> mapped(nw), parts(np), res(np);
    vector<size_t> ecnt(nw, 0), ccnt(nw, 0);
    atomic<bool> ok{true};
    vector<thread> mappers, reducers;
    for (int w = 0; w < nw; w++) {
        mappers.emplace_back([&, w]() {
            size_t since = 0;
            auto emit = [&](const string& k, const string& v) {
                ecnt[w]++;
                auto& b = mapped[w][k];
                b.push_back(v);
                if (++since >= COMBINE_BATCH) { b = combiner(k, b); since = 0; }
            };
            for (size_t s = w; s < splits.size() && ok; s += nw) {
                const auto& sp = splits[s];
                ifstream in(sp.path, ios::binary);
                if (!in) { cerr << ("Cannot open " + sp.path + '\n'); ok = false; return; }
                if (sp.begin > 0) {
                    in.seekg(streamoff(sp.begin - 1));
                    string skip; getline(in, skip);
                }
                for (string line;;) {
                    auto pos = in.tellg();
                    if (pos < 0 || uint64_t(pos) >= sp.end || !getline(in, line)) break;
                    if (!line.empty() && line.back() == '\r') line.pop_back();
                    mapper(line, emit);
                }
                if (in.bad()) { cerr << ("Read error in " + sp.path + '\n'); ok = false; return; }
            }
            for (auto& [k, vals] : mapped[w]) {
                vals = combiner(k, vals); ccnt[w] += vals.size();
            }
        });
    }
    for (auto& t : mappers) t.join();
    if (!ok) return false;

    size_t tot_e = 0, tot_c = 0, ukeys = 0, active = 0, out_lines = 0;
    for (int w = 0; w < nw; w++) {
        tot_e += ecnt[w]; tot_c += ccnt[w];
        if (cfg.debug)
            cerr << "[Map " << w << "] emitted=" << ecnt[w] << " -> combined=" << ccnt[w] << '\n';
    }
    for (auto& local : mapped)
        for (auto& [k, vals] : local) {
            auto& dst = parts[hash<string>{}(k) % np][k];
            dst.insert(dst.end(), make_move_iterator(vals.begin()), make_move_iterator(vals.end()));
        }
    for (const auto& p : parts) { if (!p.empty()) active++; ukeys += p.size(); }
    if (cfg.debug)
        cerr << "[Shuffle] " << tot_e << " emitted -> " << tot_c << " combined -> "
             << ukeys << " keys in " << active << " partitions\n";

    for (int p = 0; p < np; p++)
        if (!parts[p].empty())
            reducers.emplace_back([&, p]() {
                for (const auto& [k, vals] : parts[p])
                    reducer(k, vals, [&](string s) { res[p][k].push_back(move(s)); });
            });
    for (auto& t : reducers) t.join();

    GroupMap merged;
    for (auto& part : res) for (auto& [k, lines] : part) merged[k] = move(lines);
    for (const auto& [k, lines] : merged) {
        (void)k;
        for (const auto& ln : lines) { cout << ln << '\n'; out_lines++; }
    }
    if (cfg.debug) {
        double ms = chrono::duration<double, milli>(chrono::steady_clock::now() - t0).count();
        cerr << "[Reduce] " << ukeys << " keys -> " << out_lines << " lines ("
             << fixed << setprecision(3) << ms << " ms)\n";
    }
    cout.flush(); return cout.good();
}

int main(int argc, char** argv) {
    Config cfg;
    vector<string> files;
    if (!parse_args(argc, argv, cfg, files)) {
        cerr << "Usage: " << argv[0] << " [-d] [-j workers] file [file ...]\n";
        return 1;
    }
    return run_mapreduce(files, cfg) ? 0 : 1;
}
