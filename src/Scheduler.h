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
#include <vector>

using ProcessPtr = std::shared_ptr<Process>;

class Scheduler {
public:
    static Scheduler& get() { static Scheduler s; return s; }

    void init(const Config& cfg);
    void start();                       // starts the clock/CPU thread (after initialize)
    void shutdown();

    void startBatch()  { batching = true;  }   // scheduler-start
    void stopBatch()   { batching = false; }   // scheduler-stop

    ProcessPtr createProcess(const std::string& name, uint32_t memSize,
                             std::vector<Instruction> program);   // screen -s / -c / batch
    ProcessPtr find(const std::string& name);
    std::vector<ProcessPtr> allProcesses();

    // ---- stats ----
    int numCores() const { return cfg.numCpu; }
    int coresUsed();
    uint64_t totalTicks()  const { return totalTicks_; }
    uint64_t activeTicks() const { return activeTicks_; }
    uint64_t idleTicks()   const { return idleTicks_; }

private:
    Scheduler() = default;
    void clockLoop();                   // one iteration = one CPU cycle for ALL cores
    void generateBatchProcess();

    Config cfg;
    std::vector<ProcessPtr> cores;      // nullptr = idle core
    std::vector<uint64_t> quantumUsed;
    std::deque<ProcessPtr> readyQueue;
    std::vector<ProcessPtr> processes;  // everything ever created
    std::mutex mtx;

    std::thread clock;
    std::atomic<bool> running{false}, batching{false};
    std::atomic<uint64_t> totalTicks_{0}, activeTicks_{0}, idleTicks_{0};
    uint64_t cycle = 0;
    int nextPid = 1;
    std::mt19937 rng{std::random_device{}()};
};
