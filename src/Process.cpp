#include "Process.h"
#include "MemoryManager.h"
#include <algorithm>
#include <cctype>
#include <ctime>
#include <iomanip>
#include <sstream>

bool isNumber(const std::string& s); // from Instruction.cpp

static std::tm localNow() {
    std::time_t t = std::time(nullptr);
    std::tm tm{};
#ifdef _WIN32
    localtime_s(&tm, &t);
#else
    localtime_r(&t, &tm);
#endif
    return tm;
}

std::string nowTimestamp() {
    std::tm tm = localNow();
    std::ostringstream os; os << std::put_time(&tm, "(%m/%d/%Y %I:%M:%S%p)");
    return os.str();
}

std::string nowHMS() {
    std::tm tm = localNow();
    std::ostringstream os; os << std::put_time(&tm, "%H:%M:%S");
    return os.str();
}

static std::string toHex(uint32_t v) {
    std::ostringstream os; os << "0x" << std::uppercase << std::hex << v;
    return os.str();
}

static uint16_t clampU16(long long v) {
    return (uint16_t)std::clamp<long long>(v, 0, 65535);
}

// Signed decimal literal; saturates instead of overflowing (e.g. "99999999999999999999").
static long long parseSaturated(const std::string& s) {
    size_t i = 0;
    bool neg = false;
    if (i < s.size() && (s[i] == '-' || s[i] == '+')) { neg = s[i] == '-'; ++i; }
    long long v = 0;
    for (; i < s.size() && std::isdigit((unsigned char)s[i]); ++i) {
        v = v * 10 + (s[i] - '0');
        if (v > 1000000000LL) v = 1000000000LL;
    }
    return neg ? -v : v;
}

// "0x..." -> address. Returns false if it does not fit in 32 bits.
static bool parseHexAddr(const std::string& s, uint32_t& out) {
    uint64_t v = 0;
    for (size_t i = 2; i < s.size(); ++i) {
        char c = (char)std::toupper((unsigned char)s[i]);
        v = v * 16 + (uint64_t)(std::isdigit((unsigned char)c) ? c - '0' : c - 'A' + 10);
        if (v > 0xFFFFFFFFull) return false;
    }
    out = (uint32_t)v;
    return true;
}

static std::string hexText(const std::string& s) {
    std::string digits = s.substr(2);
    for (auto& c : digits) c = (char)std::toupper((unsigned char)c);
    return "0x" + digits;
}

// Page faults are resolved and the access retried right away, so another core
// cannot evict the page between the fault and the retry. A uint16 needs at most
// two pages, so a few attempts are enough unless memory has a single frame.
static constexpr int MAX_FAULT_RETRIES = 4;

Process::Process(int pid, std::string name, uint32_t memSize, std::vector<Instruction> program)
    : pid_(pid), name_(std::move(name)), memSize_(memSize), createdAt_(nowTimestamp()) {
    flatten(program, program_);
}

void Process::flatten(const std::vector<Instruction>& in, std::vector<Instruction>& out) {
    for (auto& ins : in) {
        if (ins.op == OpType::FOR) {
            long long n = ins.args.empty() ? 0 : parseSaturated(ins.args[0]);
            for (long long i = 0; i < n; ++i) flatten(ins.body, out);
        } else out.push_back(ins);
    }
}

std::vector<std::string> Process::logs() {
    std::lock_guard<std::mutex> lk(logMtx_);
    return logs_;
}

StepResult Process::step(int coreId, uint64_t delaysPerExec) {
    coreId_ = coreId;

    // A process can only run while its first page (the symbol table segment) is in a
    // frame. If no frame can be had, the scheduler takes it off the core (BLOCKED).
    uint16_t probe = 0;
    StepResult m = memRead(0, probe);
    if (m == StepResult::PAGE_FAULT || m == StepResult::BLOCKED) return m;

    // SLEEP: count down one tick at a time. state_ == SLEEPING lets the scheduler (Member 2) choose to preempt this process while it sleeps.
    if (sleepTicks_ > 0) {
        if (--sleepTicks_ == 0) state_ = ProcState::RUNNING;
        return StepResult::BUSY;
    }

    if (pc_ >= program_.size()) { state_ = ProcState::FINISHED; return StepResult::FINISHED; }

    // delays-per-exec busy wait: process stays on the CPU doing nothing. An
    // instruction takes delays-per-exec cycles in total (at least 1), so 0 and 1
    // both mean one instruction per cycle.
    if (delayCounter_ + 1 < delaysPerExec) { ++delayCounter_; return StepResult::BUSY; }

    StepResult r = execute(program_[pc_]);
    if (r == StepResult::PAGE_FAULT || r == StepResult::BLOCKED) return r; // pc_ unchanged -> instruction restarts
    if (r == StepResult::VIOLATION) { state_ = ProcState::CRASHED; return r; }

    delayCounter_ = 0;
    ++pc_;
    if (sleepTicks_ > 0) state_ = ProcState::SLEEPING;
    if (pc_ >= program_.size() && sleepTicks_ == 0) { state_ = ProcState::FINISHED; return StepResult::FINISHED; }
    return StepResult::EXECUTED;
}

// symbol table lives at virtual addresses [0, 64): var i is at byte 2*i.
bool Process::getVarAddr(const std::string& var, uint32_t& addr, bool createIfMissing) {
    auto it = symbols_.find(var);
    if (it != symbols_.end()) { addr = it->second; return true; }
    // A process smaller than the 64-byte symbol table only has room for memSize/2 variables.
    const size_t maxVars = std::min<size_t>(MAX_VARS, memSize_ / 2);
    if (!createIfMissing || symbols_.size() >= maxVars) return false;
    addr = (uint32_t)symbols_.size() * 2;
    symbols_[var] = addr;
    return true;
}

// memory access wrappers
// returns EXECUTED on success, PAGE_FAULT if the page still isn't resident
// after MAX_FAULT_RETRIES (instruction restarts next tick), VIOLATION if out of range
StepResult Process::violation(const std::string& addrText) {
    violationAddr = addrText;
    violationTime = nowHMS();
    return StepResult::VIOLATION;
}

StepResult Process::memRead(uint32_t addr, uint16_t& out) {
    auto& mm = MemoryManager::get();
    for (int attempt = 0;; ++attempt) {
        MemResult r = mm.read16(pid_, addr, out);
        if (r == MemResult::OK) return StepResult::EXECUTED;
        if (r == MemResult::VIOLATION) return violation(toHex(addr));
        if (attempt == MAX_FAULT_RETRIES) return StepResult::PAGE_FAULT;
        if (!mm.handlePageFault(pid_, addr)) return StepResult::BLOCKED;
    }
}

StepResult Process::memWrite(uint32_t addr, uint16_t value) {
    auto& mm = MemoryManager::get();
    for (int attempt = 0;; ++attempt) {
        MemResult r = mm.write16(pid_, addr, value);
        if (r == MemResult::OK) return StepResult::EXECUTED;
        if (r == MemResult::VIOLATION) return violation(toHex(addr));
        if (attempt == MAX_FAULT_RETRIES) return StepResult::PAGE_FAULT;
        if (!mm.handlePageFault(pid_, addr)) return StepResult::BLOCKED;
    }
}

// operand = literal number or variable
// undeclared variables are auto-declared as 0 (memory is zero-filled). If the symbol table is full, an unknown var reads as 0.
StepResult Process::resolve(const std::string& tok, uint16_t& out) {
    if (isNumber(tok)) { out = clampU16(parseSaturated(tok)); return StepResult::EXECUTED; }
    uint32_t addr;
    if (!getVarAddr(tok, addr, true)) { out = 0; return StepResult::EXECUTED; }
    return memRead(addr, out);
}

StepResult Process::execute(const Instruction& ins) {
    const auto& a = ins.args;
    StepResult r;
    uint16_t v1 = 0, v2 = 0;
    uint32_t addr = 0;

    switch (ins.op) {
    case OpType::PRINT: {
        std::string msg;
        for (auto& part : a) {
            if (part.size() >= 2 && part.front() == '"') msg += part.substr(1, part.size() - 2);
            else { if ((r = resolve(part, v1)) != StepResult::EXECUTED) return r; msg += std::to_string(v1); }
        }
        std::lock_guard<std::mutex> lk(logMtx_);
        logs_.push_back(nowTimestamp() + " Core:" + std::to_string(coreId_) + " \"" + msg + "\"");
        return StepResult::EXECUTED;
    }
    case OpType::DECLARE:
        if (!getVarAddr(a[0], addr, true)) return StepResult::EXECUTED; 
        return memWrite(addr, clampU16(parseSaturated(a[1])));

    case OpType::ADD:
    case OpType::SUBTRACT: {
        if ((r = resolve(a[1], v1)) != StepResult::EXECUTED) return r;
        if ((r = resolve(a[2], v2)) != StepResult::EXECUTED) return r;
        if (!getVarAddr(a[0], addr, true)) return StepResult::EXECUTED;
        long long res = ins.op == OpType::ADD ? (long long)v1 + v2 : (long long)v1 - v2;
        return memWrite(addr, clampU16(res));
    }
    case OpType::SLEEP:
        sleepTicks_ = (uint64_t)std::clamp<long long>(parseSaturated(a[0]), 0, 255);
        return StepResult::EXECUTED;

    case OpType::READ: {
        uint32_t src = 0;
        if (!parseHexAddr(a[1], src)) return violation(hexText(a[1]));
        if ((r = memRead(src, v1)) != StepResult::EXECUTED) return r;
        if (!getVarAddr(a[0], addr, true)) return StepResult::EXECUTED;
        return memWrite(addr, v1);
    }
    case OpType::WRITE: {
        uint32_t dst = 0;
        if (!parseHexAddr(a[0], dst)) return violation(hexText(a[0]));
        if ((r = resolve(a[1], v1)) != StepResult::EXECUTED) return r;
        return memWrite(dst, v1);
    }
    case OpType::FOR:
        return StepResult::EXECUTED;
    }
    return StepResult::EXECUTED;
}