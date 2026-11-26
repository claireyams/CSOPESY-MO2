// OWNER: Member 2 (Scheduler / CPU ticks)
#include "Scheduler.h"
#include "MemoryManager.h"
#include <chrono>

void Scheduler::init(const Config& c) {
    cfg = c;
    cores.assign(cfg.numCpu, nullptr);
    quantumUsed.assign(cfg.numCpu, 0);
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

ProcessPtr Scheduler::createProcess(const std::string& name, uint32_t memSize,
                                    std::vector<Instruction> program) {
    std::lock_guard<std::mutex> lk(mtx);
    auto p = std::make_shared<Process>(nextPid++, name, memSize, std::move(program));
    processes.push_back(p);
    readyQueue.push_back(p);
    return p;
}

ProcessPtr Scheduler::find(const std::string& name) {
    std::lock_guard<std::mutex> lk(mtx);
    for (auto& p : processes) if (p->name() == name) return p;
    return nullptr;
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
    // TODO(Member 2):
    //  - name "p01", "p02", ... (check it doesn't collide with user names)
    //  - instruction count random in [minIns, maxIns]
    //  - memory: random POWER OF 2 in [minMemPerProc, maxMemPerProc]
    //  - program = generateRandomInstructions(count, mem, name, rng)
    //  - createProcess(...)   (NOTE: createProcess locks mtx; call it outside the lock)
}

void Scheduler::clockLoop() {
    auto& mm = MemoryManager::get();
    while (running) {
        if (batching && cfg.batchProcessFreq && cycle % cfg.batchProcessFreq == 0)
            generateBatchProcess();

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
        }
        ++cycle;
        // Tune this so the quiz demo is watchable but not too slow.
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
}
