// OWNER: Member 1 (Console / Config)
#include "Config.h"
#include <fstream>
#include <sstream>

bool isValidMemSize(uint64_t v) {
    return v >= 64 && v <= 65536 && (v & (v - 1)) == 0;
}

bool Config::load(const std::string& path, std::string& err) {
    std::ifstream in(path);
    if (!in) { err = "Cannot open " + path; return false; }

    std::string key, val;
    while (in >> key >> val) {
        // strip quotes, e.g. scheduler "rr"
        if (!val.empty() && val.front() == '"') val = val.substr(1, val.size() - 2);
        try {
            if      (key == "num-cpu")            numCpu = std::stoi(val);
            else if (key == "scheduler")          scheduler = val;
            else if (key == "quantum-cycles")     quantumCycles = std::stoull(val);
            else if (key == "batch-process-freq") batchProcessFreq = std::stoull(val);
            else if (key == "min-ins")            minIns = std::stoull(val);
            else if (key == "max-ins")            maxIns = std::stoull(val);
            else if (key == "delays-per-exec" || key == "delay-per-exec") delaysPerExec = std::stoull(val);
            else if (key == "max-overall-mem")    maxOverallMem = (uint32_t)std::stoul(val);
            else if (key == "mem-per-frame")      memPerFrame = (uint32_t)std::stoul(val);
            else if (key == "min-mem-per-proc")   minMemPerProc = (uint32_t)std::stoul(val);
            else if (key == "max-mem-per-proc")   maxMemPerProc = (uint32_t)std::stoul(val);
            else { err = "Unknown config key: " + key; return false; }
        } catch (...) { err = "Bad value for " + key; return false; }
    }

    // TODO(Member 1): validate every range from the spec and give clear messages.
    // e.g. numCpu in [1,128], scheduler is fcfs|rr, minIns <= maxIns,
    //      all 4 memory params pass isValidMemSize(), minMemPerProc <= maxMemPerProc,
    //      memPerFrame <= maxOverallMem.
    if (!isValidMemSize(maxOverallMem) || !isValidMemSize(memPerFrame) ||
        !isValidMemSize(minMemPerProc) || !isValidMemSize(maxMemPerProc)) {
        err = "Memory parameters must be powers of 2 in [64, 65536]";
        return false;
    }
    return true;
}
