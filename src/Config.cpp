// OWNER: Member 1 (Console / Config)
#include "Config.h"
#include <cctype>
#include <fstream>
#include <set>
#include <sstream>

bool isValidMemSize(uint64_t v) {
    return v >= 64 && v <= 65536 && (v & (v - 1)) == 0;
}

// config.txt memory values: any power of 2 in [2, 2^20]. This is wider than the
// screen -s / screen -c range so test configs with small frames (e.g. 32) load.
bool isValidConfigMem(uint64_t v) {
    return v >= MIN_CONFIG_MEM && v <= MAX_CONFIG_MEM && (v & (v - 1)) == 0;
}

// Whole-string unsigned parse. Rejects "", "-5", "+5", "12abc", "1.5" and
// values that overflow uint64 (std::stoull silently accepts most of these).
static bool parseUnsigned(const std::string& s, uint64_t& out) {
    if (s.empty()) return false;
    uint64_t v = 0;
    for (char c : s) {
        if (!std::isdigit((unsigned char)c)) return false;
        uint64_t d = (uint64_t)(c - '0');
        if (v > (UINT64_MAX - d) / 10) return false;
        v = v * 10 + d;
    }
    out = v;
    return true;
}

static std::string rangeMsg(const std::string& key, uint64_t lo, uint64_t hi) {
    return key + " must be an integer in [" + std::to_string(lo) + ", " + std::to_string(hi) + "]";
}

bool Config::load(const std::string& path, std::string& err) {
    std::ifstream in(path);
    if (!in) { err = "Cannot open " + path; return false; }

    constexpr uint64_t MAX_CYCLES = uint64_t{1} << 32;   // 2^32
    static const std::set<std::string> required = {
        "num-cpu", "scheduler", "quantum-cycles", "batch-process-freq", "min-ins", "max-ins",
        "delays-per-exec", "max-overall-mem", "mem-per-frame", "min-mem-per-proc", "max-mem-per-proc"};
    std::set<std::string> seen;

    std::string line;
    int lineNo = 0;
    while (std::getline(in, line)) {
        ++lineNo;
        std::istringstream ls(line);
        std::string key, val, extra;
        if (!(ls >> key)) continue;                       // blank line
        if (key[0] == '#') continue;                      // comment
        if (!(ls >> val)) { err = "Missing value for " + key + " (line " + std::to_string(lineNo) + ")"; return false; }
        if (ls >> extra) { err = "Too many values for " + key + " (line " + std::to_string(lineNo) + ")"; return false; }

        // strip quotes, e.g. scheduler "rr"
        if (val.size() >= 2 && val.front() == '"' && val.back() == '"') val = val.substr(1, val.size() - 2);
        if (key == "delay-per-exec") key = "delays-per-exec";   // accept both spellings

        if (key == "scheduler") {
            for (auto& c : val) c = (char)std::tolower((unsigned char)c);
            if (val != "fcfs" && val != "rr") { err = "scheduler must be \"fcfs\" or \"rr\""; return false; }
            scheduler = val;
            seen.insert(key);
            continue;
        }
        if (!required.count(key)) { err = "Unknown config key: " + key; return false; }

        uint64_t v = 0;
        bool ok = parseUnsigned(val, v);
        auto bad = [&](uint64_t lo, uint64_t hi) { err = rangeMsg(key, lo, hi) + " (got " + val + ")"; return false; };
        auto badMem = [&]() { err = key + " must be a power of 2 in [" + std::to_string(MIN_CONFIG_MEM) + ", " +
                                             std::to_string(MAX_CONFIG_MEM) + "] (got " + val + ")"; return false; };

        if (key == "num-cpu") {
            if (!ok || v < 1 || v > 128) return bad(1, 128);
            numCpu = (int)v;
        } else if (key == "quantum-cycles") {
            // 0 is allowed here: the quantum has no effect under fcfs. The rr-only
            // lower bound of 1 is checked after the whole file is read.
            if (!ok || v > MAX_CYCLES) return bad(0, MAX_CYCLES);
            quantumCycles = v;
        } else if (key == "batch-process-freq") {
            if (!ok || v < 1 || v > MAX_CYCLES) return bad(1, MAX_CYCLES);
            batchProcessFreq = v;
        } else if (key == "min-ins") {
            if (!ok || v < 1 || v > MAX_CYCLES) return bad(1, MAX_CYCLES);
            minIns = v;
        } else if (key == "max-ins") {
            if (!ok || v < 1 || v > MAX_CYCLES) return bad(1, MAX_CYCLES);
            maxIns = v;
        } else if (key == "delays-per-exec") {
            if (!ok || v > MAX_CYCLES) return bad(0, MAX_CYCLES);
            delaysPerExec = v;
        } else {   // memory settings
            if (!ok || !isValidConfigMem(v)) return badMem();
            if      (key == "max-overall-mem")  maxOverallMem = (uint32_t)v;
            else if (key == "mem-per-frame")    memPerFrame   = (uint32_t)v;
            else if (key == "min-mem-per-proc") minMemPerProc = (uint32_t)v;
            else                                maxMemPerProc = (uint32_t)v;
        }
        seen.insert(key);
    }

    for (auto& k : required)
        if (!seen.count(k)) { err = "Missing config key: " + k; return false; }

    // cross-field checks
    if (scheduler == "rr" && quantumCycles < 1) { err = "quantum-cycles must be in [1, 4294967296] when scheduler is rr"; return false; }
    if (minIns > maxIns) { err = "min-ins must be <= max-ins"; return false; }
    if (minMemPerProc > maxMemPerProc) { err = "min-mem-per-proc must be <= max-mem-per-proc"; return false; }
    if (memPerFrame > maxOverallMem) { err = "mem-per-frame must be <= max-overall-mem"; return false; }
    return true;
}
