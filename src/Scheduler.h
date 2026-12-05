// OWNER: Member 2 (Scheduler / CPU ticks)
#pragma once
#include "Config.h"
#include "Process.h"
#include <atomic>
#include <deque>
#include <memory>
#include <mutex>
#include <random>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <vector>

using ProcessPtr = std::shared_ptr<Process>;

struct CpuTicks {
    uint64_t idle = 0;    // No process assigned.
    uint64_t active = 0;  // An instruction completed.
    uint64_t total = 0;   // Includes occupied ticks without instruction progress.
};

class Scheduler {
public:
    static Scheduler& get() { static Scheduler s; return s; }

    void init(const Config& cfg);
    void start();                       // starts the clock/CPU thread (after initialize)
    void shutdown();

    void startBatch();                  // scheduler-start
    void stopBatch();                   // scheduler-stop

    // Returns nullptr if the name is already in use.
    ProcessPtr createProcess(const std::string& name, uint32_t memSize,
                             std::vector<Instruction> program);   // screen -s / -c
    ProcessPtr find(const std::string& name);
    std::vector<ProcessPtr> allProcesses();

    // ---- stats ----
    int numCores() const { return cfg.numCpu; }
    int coresUsed();
    CpuTicks cpuTicks() const;
    uint64_t totalTicks()  const { return cpuTicks().total; }
    uint64_t activeTicks() const { return cpuTicks().active; }
    uint64_t idleTicks()   const { return cpuTicks().idle; }

private:
    Scheduler() = default;
    void clockLoop();                   // one iteration = one CPU cycle for ALL cores
    // These helpers are called with mtx held.
    ProcessPtr enqueueProcess(const std::string& name, uint32_t memSize,
                              std::vector<Instruction> program);
    void generateBatchProcess();
    void dispatch(int coreId);

    struct Core {
        ProcessPtr process;
        uint64_t quantumUsed = 0;
        bool retryingPageFault = false;
    };

    Config cfg;
    std::vector<Core> cores;
    std::deque<ProcessPtr> readyQueue;
    std::vector<ProcessPtr> sleeping;   // ran SLEEP: off the CPU until the sleep ends
    std::vector<ProcessPtr> processes;  // everything ever created
    std::unordered_map<std::string, ProcessPtr> processesByName;
    std::unordered_set<int> allocatedPids;
    std::unordered_set<int> batchPids;  // processes made by scheduler-start / scheduler-test
    mutable std::mutex mtx;

    std::thread clock;
    std::atomic<bool> running{false};
    CpuTicks tickCounts;
    bool batching = false;
    uint64_t batchCycles = 0;
    uint64_t nextBatchNumber = 1;
    int nextPid = 1;
    std::mt19937 rng{std::random_device{}()};
};
