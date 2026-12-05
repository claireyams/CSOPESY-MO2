// OWNER: Member 1 (Console / Config)
#pragma once
#include <cstdint>
#include <string>

struct Config {
    // ---- From MO1 ----
    int         numCpu           = 4;      // [1, 128]
    std::string scheduler        = "rr";   // "fcfs" | "rr"
    uint64_t    quantumCycles    = 5;      // [1, 2^32]
    uint64_t    batchProcessFreq = 1;      // [1, 2^32]
    uint64_t    minIns           = 1000;   // [1, 2^32]
    uint64_t    maxIns           = 2000;   // [1, 2^32]
    uint64_t    delaysPerExec    = 0;      // [0, 2^32]

    // ---- New for MO2 (all: power of 2 in [2^6, 2^16]) ----
    uint32_t maxOverallMem = 16384;
    uint32_t memPerFrame   = 256;
    uint32_t minMemPerProc = 512;
    uint32_t maxMemPerProc = 4096;

    uint32_t numFrames() const { return maxOverallMem / memPerFrame; }

    // Reads space-separated "key value" pairs. Returns false + err on bad input.
    bool load(const std::string& path, std::string& err);
};

// true if v is a power of 2 within [64, 65536]
bool isValidMemSize(uint64_t v);

// true if v is a power of 2 within [MIN_CONFIG_MEM, MAX_CONFIG_MEM] (config.txt values)
constexpr uint64_t MIN_CONFIG_MEM = 2;
constexpr uint64_t MAX_CONFIG_MEM = uint64_t{1} << 20;
bool isValidConfigMem(uint64_t v);
