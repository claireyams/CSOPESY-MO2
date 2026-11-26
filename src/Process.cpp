// OWNER: Member 3 (Process / Instructions)
#pragma once
#include "Instruction.h"
#include <atomic>
#include <cstdint>
#include <map>
#include <mutex>
#include <string>
#include <vector>

enum class ProcState { READY, RUNNING, SLEEPING, FINISHED, CRASHED };
enum class StepResult { EXECUTED, PAGE_FAULT, BUSY, FINISHED, VIOLATION };

class Process {
public:
    static constexpr uint32_t SYMBOL_TABLE_SIZE = 64;   // bytes, at vaddr [0,64)
    static constexpr int      MAX_VARS          = 32;

    Process(int pid, std::string name, uint32_t memSize, std::vector<Instruction> program);

    // Called by a CPU core once per tick. Handles delays-per-exec busy-wait,
    // SLEEP, page faults (call MemoryManager::handlePageFault then retry).
    StepResult step(int coreId, uint64_t delaysPerExec);

    // ---- getters ----
    int pid() const { return pid_; }
    const std::string& name() const { return name_; }
    uint32_t memSize() const { return memSize_; }
    size_t pc() const { return pc_; }
    size_t totalInstructions() const { return program_.size(); }
    ProcState state() const { return state_; }
    void setState(ProcState s) { state_ = s; }
    int coreId() const { return coreId_; }
    const std::string& createdAt() const { return createdAt_; }

    std::vector<std::string> logs();                    // for screen -r / process-smi
    // Set when state == CRASHED (for screen -r message)
    std::string violationTime, violationAddr;

private:
    int pid_;
    std::string name_;
    uint32_t memSize_;
    std::vector<Instruction> program_;   // FLATTENED (FOR loops unrolled)
    size_t pc_ = 0;
    std::atomic<ProcState> state_{ProcState::READY};
    int coreId_ = -1;
    std::string createdAt_;
    uint64_t delayCounter_ = 0, sleepTicks_ = 0;

    std::map<std::string, uint32_t> symbols_;   // var name -> vaddr in [0,64)
    std::vector<std::string> logs_;
    std::mutex logMtx_;

    StepResult execute(const Instruction& ins);   // one instruction
    // Helpers: resolve operand (var or literal), get/declare var address.
    bool getVarAddr(const std::string& var, uint32_t& addr, bool createIfMissing);
    static void flatten(const std::vector<Instruction>& in, std::vector<Instruction>& out);
};

std::string nowTimestamp();   // "(MM/DD/YYYY HH:MM:SSAM)"
std::string nowHMS();         // "HH:MM:SS" for violation message
