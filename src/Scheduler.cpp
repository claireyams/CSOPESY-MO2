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
    cores.assign(cfg.numCpu, Core{});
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
    int n = 0; for (const auto& core : cores) if (core.process) ++n;
    return n;
}

CpuTicks Scheduler::cpuTicks() const {
    std::lock_guard<std::mutex> lk(mtx);
    return tickCounts;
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
    batchPids.insert(enqueueProcess(name, memSize, std::move(program))->pid());
}

void Scheduler::dispatch(int coreId) {
    auto process = std::move(readyQueue.front());
    readyQueue.pop_front();

    const int pid = process->pid();
    // A batch process larger than all of physical memory can never be loaded: it
    // waits in the ready queue and never runs. (screen -s / screen -c processes
    // still run past this limit through demand paging.)
    if (batchPids.count(pid) && process->memSize() > cfg.maxOverallMem) {
        readyQueue.push_back(std::move(process));
        return;
    }
    if (allocatedPids.count(pid) == 0) {
        if (!MemoryManager::get().allocate(pid, process->memSize())) {
            readyQueue.push_back(std::move(process));
            return;
        }
        allocatedPids.insert(pid);
    }

    auto& mm = MemoryManager::get();
    auto& core = cores[coreId];
    if (core.process) {
        mm.setOnCpu(core.process->pid(), false);
        core.process->preempt();
        readyQueue.push_back(std::move(core.process));
    }
    core = Core{std::move(process)};
    core.process->dispatchTo(coreId);
    mm.setOnCpu(pid, true);
}

void Scheduler::clockLoop() {
    auto& mm = MemoryManager::get();
    while (running) {
        {
            std::lock_guard<std::mutex> lk(mtx);
            // Sleeping processes count down off the CPU and rejoin the ready queue.
            for (size_t i = 0; i < sleeping.size();) {
                if (sleeping[i]->tickSleep()) {
                    readyQueue.push_back(std::move(sleeping[i]));
                    sleeping.erase(sleeping.begin() + (long)i);
                } else ++i;
            }
            for (int i = 0; i < cfg.numCpu && !readyQueue.empty(); ++i) {
                if (!cores[i].process) dispatch(i);
            }

            const bool roundRobin = cfg.scheduler == "rr";
            if (roundRobin) {
                // Handle arrivals at the tick boundary before any core steps.
                for (int i = 0; i < cfg.numCpu && !readyQueue.empty(); ++i) {
                    const auto& core = cores[i];
                    if (core.process && core.quantumUsed == cfg.quantumCycles &&
                        !core.retryingPageFault) {
                        dispatch(i);
                    }
                }
            }

            std::vector<int> sleptCores;        // cores a SLEEP gave up this cycle
            for (int i = 0; i < cfg.numCpu; ++i) {
                auto& core = cores[i];
                ++tickCounts.total;
                if (!core.process) {
                    ++tickCounts.idle;
                    continue;
                }

                const auto previousPc = core.process->pc();
                StepResult r = core.process->step(i, cfg.delaysPerExec);
                if (core.process->pc() != previousPc) ++tickCounts.active;
                if (roundRobin && core.quantumUsed < cfg.quantumCycles) {
                    ++core.quantumUsed;
                }
                core.retryingPageFault = r == StepResult::PAGE_FAULT;

                if (r == StepResult::BLOCKED) {
                    // No frame is free and every used frame belongs to a process on
                    // another core: give up the core and wait in the ready queue.
                    mm.setOnCpu(core.process->pid(), false);
                    core.process->preempt();
                    readyQueue.push_back(std::move(core.process));
                    core = Core{};
                    ++tickCounts.idle;
                    continue;
                }
                if (r == StepResult::EXECUTED && core.process->isSleeping()) {
                    // SLEEP gives up the CPU; another process can use the core.
                    mm.setOnCpu(core.process->pid(), false);
                    core.process->leaveCpuToSleep();
                    sleeping.push_back(std::move(core.process));
                    core = Core{};
                    sleptCores.push_back(i);
                    continue;
                }
                if (r == StepResult::FINISHED || r == StepResult::VIOLATION) {
                    const int pid = core.process->pid();
                    mm.release(pid);
                    allocatedPids.erase(pid);
                    core = Core{};
                }
            }
            if (batching && ++batchCycles == cfg.batchProcessFreq) {
                generateBatchProcess();
                batchCycles = 0;
            }
            // Context switch right away: the next ready process takes a core that a
            // SLEEP gave up, so the core is not left empty until the next cycle.
            for (int i : sleptCores) {
                if (readyQueue.empty()) break;
                if (!cores[i].process) dispatch(i);
            }
        }
        mm.flushBackingStore();         // keep csopesy-backing-store.txt current
        // Tune this so the quiz demo is watchable but not too slow.
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
}
