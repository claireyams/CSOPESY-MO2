// OWNER: Member 1 (Console / Config)
#include "Console.h"
#include "Config.h"
#include "MemoryManager.h"
#include "Scheduler.h"
#include <fstream>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <utility>

static Config g_cfg;

std::vector<std::string> Console::tokenize(const std::string& s) {
    std::istringstream is(s); std::vector<std::string> t; std::string w;
    while (is >> w) t.push_back(w);
    return t;
}

void Console::printHeader() {
    // TODO(Member 1): reuse your MO1 ASCII header + group names
    std::cout << "CSOPESY - Multitasking OS Emulator\n"
              << "Type 'initialize' to start, 'exit' to quit.\n";
}

void Console::run() {
    printHeader();
    std::string line;
    while (true) {
        std::cout << "root:\\> " << std::flush;
        if (!std::getline(std::cin, line)) break;
        if (line == "exit") break;
        handleMain(line);
    }
    Scheduler::get().shutdown();
}

void Console::handleMain(const std::string& line) {
    auto t = tokenize(line);
    if (t.empty()) return;
    const std::string& cmd = t[0];

    if (cmd == "initialize") { cmdInitialize(); return; }
    if (!initialized) { std::cout << "Please run 'initialize' first.\n"; return; }

    if (cmd == "screen" && t.size() >= 2) {
        if      (t[1] == "-s")  cmdScreenS(t);
        else if (t[1] == "-c")  cmdScreenC(line);
        else if (t[1] == "-r" && t.size() >= 3) cmdScreenR(t[2]);
        else if (t[1] == "-ls") cmdScreenLs(std::cout);
        else std::cout << "invalid command\n";
    }
    else if (cmd == "scheduler-start") { Scheduler::get().startBatch(); std::cout << "Batch process generation started.\n"; }
    else if (cmd == "scheduler-stop")  { Scheduler::get().stopBatch();  std::cout << "Batch process generation stopped.\n"; }
    else if (cmd == "report-util")     cmdReportUtil();
    else if (cmd == "process-smi")     cmdProcessSmi();
    else if (cmd == "vmstat")          cmdVmstat();
    else std::cout << "invalid command\n";
}

void Console::cmdInitialize() {
    if (initialized) {
        std::cout << "Already initialized.\n";
        return;
    }
    std::string err;
    if (!g_cfg.load("config.txt", err)) { std::cout << "Config error: " << err << "\n"; return; }
    MemoryManager::get().init(g_cfg);
    Scheduler::get().init(g_cfg);
    Scheduler::get().start();
    initialized = true;
    std::cout << "Initialized: " << g_cfg.numCpu << " CPU(s), " << g_cfg.scheduler
              << ", " << g_cfg.maxOverallMem << " bytes / " << g_cfg.numFrames() << " frames\n";
}

// screen -s <name> <mem>
void Console::cmdScreenS(const std::vector<std::string>& t) {
    if (t.size() < 4) { std::cout << "Usage: screen -s <process_name> <process_memory_size>\n"; return; }
    uint64_t mem = 0;
    try { mem = std::stoull(t[3]); } catch (...) {}
    if (!isValidMemSize(mem)) { std::cout << "invalid memory allocation\n"; return; }

    // TODO(Member 1/3): instruction count + random program like batch processes
    std::mt19937 rng{std::random_device{}()};
    auto prog = generateRandomInstructions(g_cfg.minIns, (uint32_t)mem, t[2], rng);
    if (!Scheduler::get().createProcess(t[2], (uint32_t)mem, std::move(prog))) {
        std::cout << "Process " << t[2] << " already exists.\n";
        return;
    }
    screenLoop(t[2]);
}

// screen -c <name> <mem> "<instructions>"
void Console::cmdScreenC(const std::string& line) {
    size_t q1 = line.find('"'), q2 = line.rfind('"');
    if (q1 == std::string::npos || q2 == q1) { std::cout << "invalid command\n"; return; }
    auto head = tokenize(line.substr(0, q1));     // screen -c name [mem]
    std::string body = line.substr(q1 + 1, q2 - q1 - 1);
    if (head.size() < 3) { std::cout << "invalid command\n"; return; }

    // The spec's sample omits the size; default to min-mem-per-proc if missing.
    uint64_t mem = g_cfg.minMemPerProc;
    if (head.size() >= 4) { try { mem = std::stoull(head[3]); } catch (...) { mem = 0; } }
    if (!isValidMemSize(mem)) { std::cout << "invalid memory allocation\n"; return; }

    std::vector<Instruction> prog; std::string err;
    if (!parseInstructions(body, prog, err)) { std::cout << err << "\n"; return; }
    size_t instructionCount = prog.size();
    if (!Scheduler::get().createProcess(head[2], (uint32_t)mem, std::move(prog))) {
        std::cout << "Process " << head[2] << " already exists.\n";
        return;
    }
    std::cout << "Process " << head[2] << " created with " << instructionCount << " instruction(s).\n";
}

void Console::cmdScreenR(const std::string& name) {
    auto p = Scheduler::get().find(name);
    if (p && p->state() == ProcState::CRASHED) {
        std::cout << "Process " << name << " shut down due to memory access violation error that occurred at "
                  << p->violationTime << ". " << p->violationAddr << " invalid.\n";
        return;
    }
    if (!p || p->state() == ProcState::FINISHED) { std::cout << "Process " << name << " not found.\n"; return; }
    screenLoop(name);
}

void Console::screenLoop(const std::string& procName) {
    std::string line;
    std::cout << "\n[Attached to " << procName << "]  commands: process-smi, exit\n";
    while (true) {
        std::cout << procName << ":\\> " << std::flush;
        if (!std::getline(std::cin, line) || line == "exit") break;
        if (line == "process-smi") {
            auto p = Scheduler::get().find(procName);
            if (!p) break;
            std::cout << "Process name: " << p->name() << "\nID: " << p->pid() << "\nLogs:\n";
            for (auto& l : p->logs()) std::cout << l << "\n";
            std::cout << "\nCurrent instruction line: " << p->pc()
                      << "\nLines of code: " << p->totalInstructions() << "\n";
            if (p->state() == ProcState::FINISHED) std::cout << "\nFinished!\n";
        } else std::cout << "invalid command\n";
    }
    std::cout << "\n";
}

void Console::cmdScreenLs(std::ostream& out) {
    // TODO(Member 1): port MO1 format (CPU utilization, cores used/available,
    //  Running processes w/ core + progress, Finished processes)
    auto& s = Scheduler::get();
    out << "CPU utilization: " << (s.numCores() ? s.coresUsed() * 100 / s.numCores() : 0) << "%\n";
    out << "Cores used: " << s.coresUsed() << "\nCores available: " << s.numCores() - s.coresUsed() << "\n";
    out << "--------------------------------------\nRunning processes:\n";
    for (auto& p : s.allProcesses())
        if (p->state() != ProcState::FINISHED && p->state() != ProcState::CRASHED)
            out << p->name() << "\t" << p->createdAt() << "\tCore: " << p->coreId()
                << "\t" << p->pc() << " / " << p->totalInstructions() << "\n";
    out << "\nFinished processes:\n";
    for (auto& p : s.allProcesses())
        if (p->state() == ProcState::FINISHED)
            out << p->name() << "\t" << p->createdAt() << "\tFinished\t"
                << p->totalInstructions() << " / " << p->totalInstructions() << "\n";
    out << "--------------------------------------\n";
}

void Console::cmdReportUtil() {
    std::ofstream f("csopesy-log.txt");
    cmdScreenLs(f);
    std::cout << "Report generated at csopesy-log.txt\n";
}

void Console::cmdProcessSmi() {
    // TODO(Member 1): match the nvidia-smi style mockup in the spec
    auto& mm = MemoryManager::get(); auto& s = Scheduler::get();
    uint32_t used = mm.usedMemory(), total = mm.totalMemory();
    std::cout << "--------------------------------------------\n"
              << "| PROCESS-SMI V01.00   Driver Version: 01.00 |\n"
              << "--------------------------------------------\n"
              << "CPU-Util: " << (s.numCores() ? s.coresUsed() * 100 / s.numCores() : 0) << "%\n"
              << "Memory Usage: " << used << "B / " << total << "B\n"
              << "Memory Util: " << (total ? used * 100 / total : 0) << "%\n"
              << "============================================\n"
              << "Running processes and memory usage:\n"
              << "--------------------------------------------\n";
    for (auto& info : mm.snapshot()) {
        std::string name = "pid" + std::to_string(info.pid);
        for (auto& p : s.allProcesses()) if (p->pid() == info.pid) name = p->name();
        std::cout << std::left << std::setw(12) << name << info.residentBytes << "B\n";
    }
    std::cout << "--------------------------------------------\n";
}

void Console::cmdVmstat() {
    auto& mm = MemoryManager::get(); auto& s = Scheduler::get();
    const auto ticks = s.cpuTicks();
    auto row = [](uint64_t v, const char* label) {
        std::cout << std::right << std::setw(12) << v << "  " << label << "\n";
    };
    row(mm.totalMemory(), "B total memory");
    row(mm.usedMemory(),  "B used memory");
    row(mm.freeMemory(),  "B free memory");
    row(ticks.idle,       "idle cpu ticks");
    row(ticks.active,     "active cpu ticks");
    row(ticks.total,      "total cpu ticks");
    row(mm.numPagedIn(),  "num paged in");
    row(mm.numPagedOut(), "num paged out");
}
