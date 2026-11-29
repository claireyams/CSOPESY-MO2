// OWNER: Member 2 (Scheduler / CPU ticks)
#include "Scheduler.h"
#include "MemoryManager.h"
#include <chrono>
#include <iomanip>
#include <sstream>
#include <utility>

void Scheduler::init(const Config& c) {
    std::lock_guard<std::mutex> lk(mtx);
    cfg = c;
    cores.assign(cfg.numCpu, nullptr);
    quantumUsed.assign(cfg.numCpu, 0);
    batchCycles = 0;
}

void Scheduler::start() {
    if (running) return;
    running = true;
    clock = std::thread(&Scheduler::clockLoop, this);
}

void Scheduler::shutdown() {
    running = false;
    if (clock.joinable()) clock.join();
}

void Scheduler::startBatch() {
    std::lock_guard<std::mutex> lk(mtx);
    batching = true;
}

void Scheduler::stopBatch() {
    std::lock_guard<std::mutex> lk(mtx);
    batching = false;
    batchCycles = 0;
}

ProcessPtr Scheduler::createProcess(const std::string& name, uint32_t memSize,
                                    std::vector<Instruction> program) {
    std::lock_guard<std::mutex> lk(mtx);
    if (processesByName.count(name) != 0) return nullptr;
    return enqueueProcess(name, memSize, std::move(program));
}

ProcessPtr Scheduler::enqueueProcess(const std::string& name, uint32_t memSize,
                                     std::vector<Instruction> program) {
    auto p = std::make_shared<Process>(nextPid++, name, memSize, std::move(program));
    processesByName.emplace(name, p);
    processes.push_back(p);
    readyQueue.push_back(p);
    return p;
}

ProcessPtr Scheduler::find(const std::string& name) {
    std::lock_guard<std::mutex> lk(mtx);
    auto it = processesByName.find(name);
    return it == processesByName.end() ? nullptr : it->second;
}

std::vector<ProcessPtr> Scheduler::allProcesses() {
    std::lock_guard<std::mutex> lk(mtx);
    return processes;
}

int Scheduler::coresUsed() {
    std::lock_guard<std::mutex> lk(mtx);
    int n = 0; for (auto& c : cores) if (c) ++n;
    return n;
}

void Scheduler::generateBatchProcess() {
    std::string name;
    do {
        std::ostringstream formattedName;
        formattedName << 'p' << std::setw(2) << std::setfill('0') << nextBatchNumber++;
        name = formattedName.str();
    } while (processesByName.count(name) != 0);

    std::vector<uint32_t> memorySizes;
    for (uint32_t size = cfg.minMemPerProc; size <= cfg.maxMemPerProc; size *= 2) {
        memorySizes.push_back(size);
    }
    std::uniform_int_distribution<size_t> memoryIndex(0, memorySizes.size() - 1);
    std::uniform_int_distribution<uint64_t> instructionCount(cfg.minIns, cfg.maxIns);
    uint32_t memSize = memorySizes[memoryIndex(rng)];
    auto program = generateRandomInstructions(instructionCount(rng), memSize, name, rng);
    enqueueProcess(name, memSize, std::move(program));
}

void Scheduler::clockLoop() {
    auto& mm = MemoryManager::get();
    while (running) {
        {
            std::lock_guard<std::mutex> lk(mtx);
            for (int i = 0; i < cfg.numCpu; ++i) {
                // 1. Dispatch: idle core takes next READY process.
                //    Memory is set up only when assigned a CPU (spec):
                //    first dispatch -> mm.allocate(pid, memSize)
                if (!cores[i] && !readyQueue.empty()) {
                    cores[i] = readyQueue.front(); readyQueue.pop_front();
                    cores[i]->setState(ProcState::RUNNING);
                    quantumUsed[i] = 0;
                    // TODO(Member 2): call mm.allocate() only the FIRST time this process runs
                }

                ++totalTicks_;
                if (!cores[i]) { ++idleTicks_; continue; }
                ++activeTicks_;

                // 2. Execute one tick
                StepResult r = cores[i]->step(i, cfg.delaysPerExec);
                ++quantumUsed[i];

                // 3. Handle result
                // TODO(Member 2):
                //  - FINISHED / VIOLATION: mm.release(pid); cores[i] = nullptr
                //  - RR: if quantumUsed[i] >= quantumCycles -> set READY, push to back
                //        of readyQueue, cores[i] = nullptr (preempt)
                //  - FCFS: keep running until finished
                //  - PAGE_FAULT: process stays on core; instruction is retried next tick
                if (r == StepResult::FINISHED || r == StepResult::VIOLATION) {
                    mm.release(cores[i]->pid());
                    cores[i] = nullptr;
                }
            }
            if (batching && ++batchCycles == cfg.batchProcessFreq) {
                generateBatchProcess();
                batchCycles = 0;
            }
        }
        // Tune this so the quiz demo is watchable but not too slow.
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
}
