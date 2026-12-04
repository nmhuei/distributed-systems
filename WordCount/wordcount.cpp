#include <algorithm>
#include <atomic>
#include <cctype>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iomanip>
#include <iostream>
#include <map>
#include <numeric>
#include <string>
#include <thread>
#include <vector>

using namespace std;
namespace fs = filesystem;

constexpr uint64_t MIN_SPLIT = 64 * 1024;
constexpr size_t COMBINE_BATCH = 4096;

struct Config { int workers = 0; bool debug = false; };
struct Split { string path; uint64_t begin = 0, end = 0; };

bool parse_args(int argc, char** argv, Config& cfg, vector<string>& files) {
    bool opts = true;
    for (int i = 1; i < argc; i++) {
        string a = argv[i];
        if (opts && a == "--") opts = false;
        else if (opts && a == "-d") cfg.debug = true;
        else if (opts && a == "-j") {
            if (++i >= argc) return false;
            try {
                size_t p = 0;
                int n = stoi(argv[i], &p);
                if (p != string(argv[i]).size() || n < 1) return false;
                cfg.workers = n;
            } catch (...) { return false; }
        } else if (opts && !a.empty() && a[0] == '-') return false;
        else files.push_back(a);
    }
    if (files.empty()) return false;
    if (cfg.workers == 0) {
        unsigned hw = thread::hardware_concurrency();
        cfg.workers = clamp<int>(hw ? int(hw) : 2, 1, 8);
    }
    return true;
}

bool make_splits(const vector<string>& files, int workers, vector<Split>& splits) {
    size_t per_file = (size_t(workers) + files.size() - 1) / files.size();
    for (const auto& path : files) {
        error_code ec;
        if (!fs::is_regular_file(fs::status(path, ec))) {
            cerr << "Cannot open " << path << '\n';
            return false;
        }
        uint64_t sz = fs::file_size(path, ec);
        if (ec) { cerr << "Cannot stat " << path << '\n'; return false; }
        size_t parts = (per_file > 1 && sz >= MIN_SPLIT)
                           ? min<size_t>(per_file, size_t(sz / MIN_SPLIT)) : 1;
        if (parts <= 1) splits.push_back({path, 0, sz});
        else
            for (size_t i = 0; i < parts; i++) {
                uint64_t b = sz * i / parts, e = sz * (i + 1) / parts;
                splits.push_back({path, b, e});
            }
    }
    return true;
}

template <class Key, class Value, class Mapper, class Combiner, class Reducer>
bool run_mr(const vector<string>& files, const Config& cfg,
            Mapper mapper, Combiner combiner, Reducer reducer) {
    auto t0 = chrono::steady_clock::now();
    vector<Split> splits;
    if (!make_splits(files, cfg.workers, splits)) return false;
    int mw = min<int>(cfg.workers, int(splits.size()));
    if (cfg.debug)
        cerr << "[MR] files=" << files.size() << ", splits=" << splits.size()
             << ", workers=" << cfg.workers << '\n';

    using GroupMap = map<Key, vector<Value>>;
    vector<GroupMap> mapped(mw);
    vector<size_t> emit_n(mw, 0), comb_n(mw, 0);
    atomic<bool> ok{true};
    vector<thread> mappers;
    for (int w = 0; w < mw; w++) {
        mappers.emplace_back([&, w]() {
            auto& local = mapped[w];
            size_t emitted = 0, combined = 0;
            auto emit = [&](const Key& k, const Value& v) {
                emitted++;
                auto& b = local[k];
                b.push_back(v);
                if (b.size() >= COMBINE_BATCH) b = combiner(k, b);
            };
            for (size_t s = w; s < splits.size() && ok; s += mw) {
                const auto& sp = splits[s];
                ifstream in(sp.path, ios::binary);
                if (!in) { cerr << "Cannot open " + sp.path + '\n'; ok = false; return; }
                string line;
                if (sp.begin > 0) {
                    in.seekg(static_cast<streamoff>(sp.begin - 1));
                    getline(in, line);
                }
                for (auto pos = in.tellg();
                     pos >= 0 && uint64_t(pos) < sp.end && getline(in, line);
                     pos = in.tellg()) {
                    if (!line.empty() && line.back() == '\r') line.pop_back();
                    mapper(line, emit);
                }
                if (in.bad()) { cerr << "Read error in " + sp.path + '\n'; ok = false; return; }
            }
            for (auto& [k, v] : local) { v = combiner(k, v); combined += v.size(); }
            emit_n[w] = emitted;
            comb_n[w] = combined;
        });
    }
    for (auto& t : mappers) t.join();
    if (!ok) return false;

    size_t tot_e = accumulate(emit_n.begin(), emit_n.end(), size_t(0));
    size_t tot_c = accumulate(comb_n.begin(), comb_n.end(), size_t(0));
    if (cfg.debug)
        for (int w = 0; w < mw; w++)
            cerr << "[Map " << w << "] emitted=" << emit_n[w]
                 << " -> combined=" << comb_n[w] << '\n';

    int np = max(1, cfg.workers);
    vector<GroupMap> partitions(np);
    hash<Key> hasher;
    for (auto& local : mapped)
        for (auto& [k, v] : local) {
            auto& d = partitions[hasher(k) % np][k];
            d.insert(d.end(), make_move_iterator(v.begin()), make_move_iterator(v.end()));
        }
    size_t keys = 0, active = 0, out_n = 0;
    for (const auto& p : partitions) { if (!p.empty()) active++; keys += p.size(); }
    if (cfg.debug)
        cerr << "[Shuffle] " << tot_e << " emitted -> " << tot_c << " combined -> "
             << keys << " keys in " << active << " partitions\n";

    vector<map<Key, vector<string>>> results(np);
    vector<thread> reducers;
    for (int p = 0; p < np; p++) {
        if (partitions[p].empty()) continue;
        reducers.emplace_back([&, p]() {
            for (const auto& [k, v] : partitions[p]) {
                auto& out = results[p][k];
                reducer(k, v, [&](string line) { out.push_back(move(line)); });
            }
        });
    }
    for (auto& t : reducers) t.join();

    map<Key, vector<string>> merged;
    for (auto& part : results) merged.merge(part);
    for (const auto& kv : merged)
        for (const auto& line : kv.second) { cout << line << '\n'; out_n++; }
    if (cfg.debug) {
        double ms = chrono::duration<double, milli>(chrono::steady_clock::now() - t0).count();
        cerr << fixed << setprecision(3) << "[Reduce] " << keys << " keys -> "
             << out_n << " lines (" << ms << " ms)\n";
    }
    cout.flush(); return cout.good();
}

template <class Emit>
void mapper(const string& line, Emit emit) {
    string word;
    for (unsigned char c : line) {
        if (isalnum(c)) word += char(tolower(c));
        else if (!word.empty()) { emit(word, 1LL); word.clear(); }
    }
    if (!word.empty()) emit(word, 1LL);
}

vector<long long> combiner(const string&, const vector<long long>& v) {
    return {accumulate(v.begin(), v.end(), 0LL)};
}

template <class EmitOut>
void reducer(const string& word, const vector<long long>& v, EmitOut out) {
    out(word + '\t' + to_string(accumulate(v.begin(), v.end(), 0LL)));
}

int main(int argc, char** argv) {
    Config cfg;
    vector<string> files;
    if (!parse_args(argc, argv, cfg, files)) {
        cerr << "Usage: " << argv[0] << " [-d] [-j workers] file [file ...]\n";
        return 1;
    }
    auto mf = [](const string& l, auto e) { mapper(l, e); };
    auto rf = [](const string& k, const vector<long long>& v, auto o) { reducer(k, v, o); };
    return run_mr<string, long long>(files, cfg, mf, combiner, rf) ? 0 : 1;
}
