#pragma once
#include "Instruction.h"
#include <atomic>
#include <cstdint>
#include <map>
#include <mutex>
#include <string>
#include <vector>

enum class ProcState { READY, RUNNING, SLEEPING, FINISHED, CRASHED };
// BLOCKED: a page fault could not get a frame because every frame belongs to a
// process running on another core. The instruction restarts once rescheduled.
enum class StepResult { EXECUTED, PAGE_FAULT, BUSY, FINISHED, VIOLATION, BLOCKED };

class Process {
public:
    static constexpr uint32_t SYMBOL_TABLE_SIZE = 64;  
    static constexpr int      MAX_VARS          = 32;

    Process(int pid, std::string name, uint32_t memSize, std::vector<Instruction> program);

    // called by a CPU core once per tick. handles delays-per-exec busy-wait, SLEEP, page faults
    StepResult step(int coreId, uint64_t delaysPerExec);

    // getters
    int pid() const { return pid_; }
    const std::string& name() const { return name_; }
    uint32_t memSize() const { return memSize_; }
    size_t pc() const { return pc_; }
    size_t totalInstructions() const { return program_.size(); }
    ProcState state() const { return state_; }
    int coreId() const { return coreId_; }
    const std::string& createdAt() const { return createdAt_; }

    void dispatchTo(int coreId) {
        coreId_ = coreId;
        state_ = sleepTicks_ > 0 ? ProcState::SLEEPING : ProcState::RUNNING;
    }
    void preempt() {
        coreId_ = -1;
        state_ = ProcState::READY;
    }
    bool isSleeping() const { return sleepTicks_ > 0; }
    // Called once per CPU cycle while the process sleeps off the CPU.
    // Returns true when the sleep is over and the process is ready again.
    bool tickSleep() {
        if (sleepTicks_ > 0 && --sleepTicks_ > 0) return false;
        state_ = ProcState::READY;
        return true;
    }
    void leaveCpuToSleep() { coreId_ = -1; }

    std::vector<std::string> logs(); // for screen -r / process-smi
    // set when state == CRASHED (for screen -r message)
    std::string violationTime, violationAddr;

private:
    int pid_;
    std::string name_;
    uint32_t memSize_;
    std::vector<Instruction> program_; 
    std::atomic<size_t> pc_{0};
    std::atomic<ProcState> state_{ProcState::READY};
    std::atomic<int> coreId_{-1};
    std::string createdAt_;
    uint64_t delayCounter_ = 0, sleepTicks_ = 0;

    std::map<std::string, uint32_t> symbols_;
    std::vector<std::string> logs_;
    std::mutex logMtx_;

    StepResult execute(const Instruction& ins); 
    // helpers
    bool getVarAddr(const std::string& var, uint32_t& addr, bool createIfMissing);
    StepResult resolve(const std::string& tok, uint16_t& out);
    StepResult memRead(uint32_t addr, uint16_t& out);
    StepResult memWrite(uint32_t addr, uint16_t value);
    StepResult violation(const std::string& addrText);
    static void flatten(const std::vector<Instruction>& in, std::vector<Instruction>& out);
};

std::string nowTimestamp(); // "(MM/DD/YYYY HH:MM:SSAM)"
std::string nowHMS(); // "HH:MM:SS" for violation message
