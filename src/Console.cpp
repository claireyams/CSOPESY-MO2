// OWNER: Member 1 (Console / Config)
#include "Console.h"
#include "Config.h"
#include "MemoryManager.h"
#include "Scheduler.h"
#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <map>
#include <sstream>
#include <utility>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <unistd.h>
#endif

static Config g_cfg;

// Group members shown in the startup header.
static const char* GROUP_MEMBERS[] = {
    "Chiu, Lance Kristoffer",
    "Ke, Xan Luo",
    "Ramirez, Diana Angela",
    "Yamsuan, Rhian Claire",
};

static const char* LAST_UPDATED = "11-30-2026";

// ---------- colors ----------
// ANSI colors, used only when stdout is a console (not a pipe or file).
static bool g_color = false;

static void enableColor() {
#ifdef _WIN32
    HANDLE h = GetStdHandle(STD_OUTPUT_HANDLE);
    DWORD mode = 0;
    if (h == INVALID_HANDLE_VALUE || !GetConsoleMode(h, &mode)) return;   // not a console
    if (!SetConsoleMode(h, mode | ENABLE_VIRTUAL_TERMINAL_PROCESSING)) return;
    g_color = true;
#else
    g_color = isatty(STDOUT_FILENO);
#endif
}

static std::string paint(const std::string& s, const char* code) {
    return g_color ? std::string(code) + s + "\033[0m" : s;
}
static std::string orange(const std::string& s) { return paint(s, "\033[38;5;208m"); }
static std::string blue(const std::string& s)   { return paint(s, "\033[38;5;33m"); }

// ---------- helpers ----------

static std::string trim(const std::string& s) {
    size_t a = s.find_first_not_of(" \t\r\n"), b = s.find_last_not_of(" \t\r\n");
    return a == std::string::npos ? "" : s.substr(a, b - a + 1);
}

// 1024 -> "1KiB", 1048576 -> "1MiB", 100 -> "100B"
static std::string fmtBytes(uint64_t v) {
    if (v && v % (1024 * 1024) == 0) return std::to_string(v / (1024 * 1024)) + "MiB";
    if (v && v % 1024 == 0)          return std::to_string(v / 1024) + "KiB";
    return std::to_string(v) + "B";
}

static int percent(uint64_t part, uint64_t whole) {
    return whole ? (int)(part * 100 / whole) : 0;
}

static int cpuUtil() {
    auto& s = Scheduler::get();
    return percent((uint64_t)s.coresUsed(), (uint64_t)s.numCores());
}

// Set when a command cleared the screen; the reprinted header already ends with a
// blank line, so the main loop skips its own.
static bool g_justCleared = false;
static bool isValidProcMem(uint64_t v);   // defined near screen -c

static void clearScreen() {
    g_justCleared = true;
#ifdef _WIN32
    std::system("cls");
#else
    std::system("clear");
#endif
}

std::vector<std::string> Console::tokenize(const std::string& s) {
    std::istringstream is(s); std::vector<std::string> t; std::string w;
    while (is >> w) t.push_back(w);
    return t;
}

void Console::printHeader() {
    std::cout <<
        "  ____ ____   ___  ____  _____ ______   __\n"
        " / ___/ ___| / _ \\|  _ \\| ____/ ___\\ \\ / /\n"
        "| |   \\___ \\| | | | |_) |  _| \\___ \\\\ V / \n"
        "| |___ ___) | |_| |  __/| |___ ___) || |  \n"
        " \\____|____/ \\___/|_|   |_____|____/ |_|  \n"
        "----------------------------------------------\n"
        "Welcome to CSOPESY Emulator!\n"
        "Multitasking OS with Demand Paging (MO2)\n"
        "\n"
        "Developers:\n";
    for (auto* name : GROUP_MEMBERS) std::cout << name << "\n";
    std::cout << "\nLast updated: " << orange(LAST_UPDATED) << "\n"
              << "----------------------------------------------\n"
              << "Type 'initialize' to start, 'clear' to clear the screen, 'exit' to quit.\n\n";
}

// ---------- main loop ----------

void Console::run() {
    enableColor();
    printHeader();
    std::string line;
    while (true) {
        std::cout << "root:\\> " << std::flush;
        if (!std::getline(std::cin, line)) break;
        line = trim(line);
        if (line == "exit") break;
        if (line.empty()) continue;
        g_justCleared = false;
        handleMain(line);
        if (!g_justCleared) std::cout << "\n";   // blank line before the next prompt
    }
    Scheduler::get().shutdown();
}

void Console::handleMain(const std::string& line) {
    auto t = tokenize(line);
    if (t.empty()) return;
    const std::string& cmd = t[0];

    if (cmd == "clear") { clearScreen(); printHeader(); return; }
    if (cmd == "initialize") {
        if (t.size() != 1) { std::cout << "Usage: initialize\n"; return; }
        cmdInitialize();
        return;
    }

    static const char* known[] = {"screen", "scheduler-start", "scheduler-test", "scheduler-stop",
                                  "report-util", "process-smi", "vmstat"};
    bool isKnown = std::find_if(std::begin(known), std::end(known),
                                [&](const char* k) { return cmd == k; }) != std::end(known);
    if (!isKnown) { std::cout << "invalid command\n"; return; }
    if (!initialized) { std::cout << "Please run 'initialize' first.\n"; return; }

    if (cmd == "screen") {
        std::string opt = t.size() >= 2 ? t[1] : "";
        if (opt == "-s") cmdScreenS(t);
        else if (opt == "-c") cmdScreenC(line);
        else if (opt == "-r") {
            if (t.size() != 3) { std::cout << "Usage: screen -r <process_name>\n"; return; }
            cmdScreenR(t[2]);
        }
        else if (opt == "-ls" && t.size() == 2) { std::cout << "\n"; cmdScreenLs(std::cout); }
        else std::cout << "invalid command\n"
                       << "Usage: screen -s <name> <mem> | screen -c <name> <mem> \"<instructions>\" | "
                          "screen -r <name> | screen -ls\n";
        return;
    }
    if (t.size() != 1) { std::cout << "invalid command\n"; return; }
    if      (cmd == "scheduler-start" || cmd == "scheduler-test") { Scheduler::get().startBatch(); std::cout << "Batch process generation started.\n"; }
    else if (cmd == "scheduler-stop")  { Scheduler::get().stopBatch();  std::cout << "Batch process generation stopped.\n"; }
    else if (cmd == "report-util")     cmdReportUtil();
    else if (cmd == "process-smi")     { std::cout << "\n"; cmdProcessSmi(); }
    else if (cmd == "vmstat")          { std::cout << "\n"; cmdVmstat(); }
}

void Console::cmdInitialize() {
    if (initialized) { std::cout << "Already initialized.\n"; return; }
    Config cfg;                       // load into a fresh copy so a bad file leaves nothing half-applied
    std::string err;
    if (!cfg.load("config.txt", err)) { std::cout << "Config error: " << err << "\n"; return; }
    g_cfg = cfg;
    MemoryManager::get().init(g_cfg);
    Scheduler::get().init(g_cfg);
    Scheduler::get().start();
    initialized = true;
    std::cout << "Initialized: " << g_cfg.numCpu << " CPU(s), " << g_cfg.scheduler
              << ", " << g_cfg.maxOverallMem << " bytes / " << g_cfg.numFrames() << " frames\n";
}

// ---------- screen -s / -c / -r ----------

// screen -s <name> <mem>
void Console::cmdScreenS(const std::vector<std::string>& t) {
    if (t.size() != 4) { std::cout << "Usage: screen -s <process_name> <process_memory_size>\n"; return; }
    const std::string& name = t[2];
    uint64_t mem = 0;
    try { size_t used = 0; mem = std::stoull(t[3], &used); if (used != t[3].size()) mem = 0; } catch (...) {}
    if (!isValidProcMem(mem)) { std::cout << "invalid memory allocation\n"; return; }

    // same random program as batch processes: [min-ins, max-ins] instructions
    std::mt19937 rng{std::random_device{}()};
    uint64_t count = std::uniform_int_distribution<uint64_t>(g_cfg.minIns, g_cfg.maxIns)(rng);
    auto prog = generateRandomInstructions(count, (uint32_t)mem, name, rng);
    if (!Scheduler::get().createProcess(name, (uint32_t)mem, std::move(prog))) {
        std::cout << "Process " << name << " already exists.\n";
        return;
    }
    screenLoop(name);
}

// Size for screen -s / screen -c: a power of 2 in [64, 65536], or any size in
// the config's own [min-mem-per-proc, max-mem-per-proc] range.
static bool isValidProcMem(uint64_t v) {
    if (isValidMemSize(v)) return true;
    return isValidConfigMem(v) && v >= g_cfg.minMemPerProc && v <= g_cfg.maxMemPerProc;
}

// Highest byte (exclusive) touched by any READ/WRITE address in the program,
// including FOR bodies. Addresses too large to fit return UINT64_MAX.
static uint64_t highestAccess(const std::vector<Instruction>& prog) {
    uint64_t top = 0;
    for (const auto& ins : prog) {
        const std::string* text = nullptr;
        if (ins.op == OpType::READ && ins.args.size() > 1) text = &ins.args[1];
        else if (ins.op == OpType::WRITE && !ins.args.empty()) text = &ins.args[0];
        else if (ins.op == OpType::FOR) top = std::max(top, highestAccess(ins.body));
        if (!text || text->size() < 3) continue;
        uint64_t v = 0;
        bool fits = true;
        for (size_t i = 2; i < text->size(); ++i) {
            char c = (char)std::toupper((unsigned char)(*text)[i]);
            v = v * 16 + (uint64_t)(std::isdigit((unsigned char)c) ? c - '0' : c - 'A' + 10);
            if (v > 0xFFFFFFFFull) { fits = false; break; }
        }
        top = std::max(top, fits ? v + 2 : UINT64_MAX);
    }
    return top;
}

// Size used when screen -c omits it: min-mem-per-proc, grown to the next power
// of two that holds every READ/WRITE address in the program (at most 65536).
// Addresses beyond 65536 still raise an access violation when executed.
static uint64_t defaultMemFor(const std::vector<Instruction>& prog) {
    uint64_t need = highestAccess(prog), mem = g_cfg.minMemPerProc;
    while (mem < need && mem < 65536) mem *= 2;
    return mem;
}

// screen -c <name> [mem] "<instructions>"
//   - the instruction string is everything between the first quote and the
//     last unescaped quote, so it may itself contain \" (or plain ") quotes
//   - \" inside the string becomes a normal quote before parsing
//   - mem may be omitted; see defaultMemFor
void Console::cmdScreenC(const std::string& line) {
    const char* usage = "Usage: screen -c <process_name> <process_memory_size> \"<instructions>\"\n";
    size_t q1 = line.find('"');
    size_t q2 = std::string::npos;
    for (size_t i = line.size(); i-- > q1 + 1 && q1 != std::string::npos;) {
        if (line[i] != '"') continue;
        size_t bs = 0;                                  // count preceding backslashes
        for (size_t j = i; j > 0 && line[j - 1] == '\\'; --j) ++bs;
        if (bs % 2 == 0) { q2 = i; break; }
    }
    if (q1 == std::string::npos || q2 == std::string::npos) {
        std::cout << "invalid command: instructions must be wrapped in double quotes\n" << usage;
        return;
    }
    if (!trim(line.substr(q2 + 1)).empty()) { std::cout << "invalid command: text after closing quote\n" << usage; return; }

    auto head = tokenize(line.substr(0, q1));          // screen -c name [mem]
    if (head.size() < 3 || head.size() > 4) { std::cout << "invalid command\n" << usage; return; }
    const std::string& name = head[2];

    const bool sizeGiven = head.size() == 4;
    uint64_t mem = 0;
    if (sizeGiven) {
        try { size_t used = 0; mem = std::stoull(head[3], &used); if (used != head[3].size()) mem = 0; } catch (...) {}
        if (!isValidProcMem(mem)) { std::cout << "invalid memory allocation\n"; return; }
    }

    std::string raw = line.substr(q1 + 1, q2 - q1 - 1), body;
    for (size_t i = 0; i < raw.size(); ++i) {
        if (raw[i] == '\\' && i + 1 < raw.size() && (raw[i + 1] == '"' || raw[i + 1] == '\\')) body += raw[++i];
        else body += raw[i];
    }
    if (trim(body).empty()) { std::cout << "invalid command: no instructions given\n"; return; }

    std::vector<Instruction> prog; std::string err;
    if (!parseInstructions(body, prog, err)) {
        std::cout << err << " (expected 1-50 valid instructions separated by ';')\n";
        return;
    }
    if (!sizeGiven) mem = defaultMemFor(prog);
    size_t instructionCount = prog.size();
    if (!Scheduler::get().createProcess(name, (uint32_t)mem, std::move(prog))) {
        std::cout << "Process " << name << " already exists.\n";
        return;
    }
    std::cout << "Process " << name << " created with " << instructionCount
              << " instruction(s), " << mem << " bytes.\n";
}

void Console::cmdScreenR(const std::string& name) {
    auto p = Scheduler::get().find(name);
    if (p && p->state() == ProcState::CRASHED) {
        std::cout << "Process " << name << " shut down due to memory access violation error that occurred at "
                  << p->violationTime << ". " << p->violationAddr << " invalid.\n";
        return;
    }
    // A finished process still opens, so its logs (PRINT output) can be checked.
    if (!p) { std::cout << "Process " << name << " not found.\n"; return; }
    screenLoop(name);
}

void Console::screenLoop(const std::string& procName) {
    clearScreen();
    auto printInfo = [&]() {
        auto p = Scheduler::get().find(procName);
        if (!p) return;
        std::cout << "Process name: " << p->name() << "\nID: " << p->pid() << "\nLogs:\n";
        for (auto& l : p->logs()) std::cout << l << "\n";
        if (p->state() == ProcState::CRASHED) {
            std::cout << "\nProcess shut down due to memory access violation error that occurred at "
                      << p->violationTime << ". " << p->violationAddr << " invalid.\n";
            return;
        }
        std::cout << "\nCurrent instruction line: " << p->pc()
                  << "\nLines of code: " << p->totalInstructions() << "\n";
        if (p->state() == ProcState::FINISHED) std::cout << "\nFinished!\n";
    };
    printInfo();
    std::cout << "\n(type 'process-smi' to refresh, 'exit' to return to the main menu)\n";

    std::string line;
    while (true) {
        std::cout << procName << ":\\> " << std::flush;
        if (!std::getline(std::cin, line)) break;
        line = trim(line);
        if (line.empty()) continue;
        if (line == "exit") break;
        if (line == "process-smi") { std::cout << "\n"; printInfo(); }
        else std::cout << "invalid command\n";
        std::cout << "\n";
    }
    clearScreen();
    printHeader();
}

// ---------- screen -ls / report-util ----------

void Console::cmdScreenLs(std::ostream& out) {
    auto& s = Scheduler::get();
    auto procs = s.allProcesses();
    int used = s.coresUsed(), total = s.numCores();

    size_t w = 10;
    for (auto& p : procs) w = std::max(w, p->name().size() + 2);
    const std::string rule(64, '-');

    out << "CPU utilization: " << percent((uint64_t)used, (uint64_t)total) << "%\n"
        << "Cores used: " << used << "\n"
        << "Cores available: " << total - used << "\n\n"
        << rule << "\nRunning processes:\n";
    for (auto& p : procs) {
        auto st = p->state();
        // On a core, or sleeping off the CPU after a SLEEP instruction.
        const bool sleepingOffCpu = st == ProcState::SLEEPING && p->coreId() < 0;
        if (st == ProcState::FINISHED || st == ProcState::CRASHED || (p->coreId() < 0 && !sleepingOffCpu)) continue;
        out << std::left << std::setw((int)w) << p->name() << p->createdAt() << "   "
            << std::setw(10) << (sleepingOffCpu ? std::string("Sleeping") : "Core: " + std::to_string(p->coreId()))
            << p->pc() << " / " << p->totalInstructions() << "\n";
    }

    out << "\nFinished processes:\n";
    for (auto& p : procs) {
        auto st = p->state();
        if (st == ProcState::FINISHED)
            out << std::left << std::setw((int)w) << p->name() << p->createdAt() << "   "
                << std::setw(10) << "Finished"
                << p->totalInstructions() << " / " << p->totalInstructions() << "\n";
        else if (st == ProcState::CRASHED)
            out << std::left << std::setw((int)w) << p->name() << p->createdAt() << "   "
                << std::setw(10) << "Crashed"
                << p->pc() << " / " << p->totalInstructions()
                << "   (memory access violation at " << p->violationAddr << ")\n";
    }
    out << rule << "\n";
}

void Console::cmdReportUtil() {
    std::ofstream f("csopesy-log.txt");
    if (!f) { std::cout << "Could not write csopesy-log.txt\n"; return; }
    cmdScreenLs(f);
    std::cout << "Report generated at csopesy-log.txt\n";
}

// ---------- process-smi / vmstat ----------

void Console::cmdProcessSmi() {
    auto& mm = MemoryManager::get(); auto& s = Scheduler::get();
    uint32_t used = mm.usedMemory(), total = mm.totalMemory();
    const std::string rule(46, '-'), dbl(46, '=');

    std::cout << blue(rule) << "\n"
              << "| PROCESS-SMI V" << orange("01.00") << "   Driver Version: " << orange("01.00") << " |\n"
              << blue(rule) << "\n"
              << "CPU-Util: " << orange(std::to_string(cpuUtil()) + "%") << "\n"
              << "Memory Usage: " << orange(fmtBytes(used) + " / " + fmtBytes(total)) << "\n"
              << "Memory Util: " << orange(std::to_string(percent(used, total)) + "%") << "\n\n"
              << blue(dbl) << "\n"
              << "Running processes " << blue("and") << " memory usage:\n"
              << blue(rule) << "\n";

    // every process on a CPU core, plus any waiting process that still has pages
    // in physical memory; the figure is its memory currently resident in frames
    std::map<int, uint32_t> resident;
    for (auto& info : mm.snapshot()) resident[info.pid] = info.residentBytes;
    auto procs = s.allProcesses();
    size_t w = 12;
    for (auto& p : procs) w = std::max(w, p->name().size() + 2);
    for (auto& p : procs) {
        auto st = p->state();
        if (st == ProcState::FINISHED || st == ProcState::CRASHED) continue;
        auto it = resident.find(p->pid());
        uint32_t bytes = it == resident.end() ? 0 : it->second;
        if (p->coreId() < 0 && bytes == 0) continue;
        std::cout << std::left << std::setw((int)w) << p->name() << orange(fmtBytes(bytes)) << "\n";
    }
    std::cout << blue(rule) << "\n";
}

void Console::cmdVmstat() {
    auto& mm = MemoryManager::get(); auto& s = Scheduler::get();
    const auto ticks = s.cpuTicks();
    // active = currently on a CPU core, inactive = waiting (ready/preempted), not yet finished
    uint64_t active = 0, inactive = 0;
    for (auto& p : s.allProcesses()) {
        auto st = p->state();
        if (st == ProcState::FINISHED || st == ProcState::CRASHED) continue;
        if (p->coreId() >= 0) ++active; else ++inactive;
    }
    auto row = [](uint64_t v, const char* label) {
        std::ostringstream num; num << std::right << std::setw(14) << v;
        std::cout << orange(num.str()) << "  " << label << "\n";
    };
    row(mm.totalMemory(), "B total memory");
    row(mm.usedMemory(),  "B used memory");
    row(mm.freeMemory(),  "B free memory");
    row(active,           "active processes");
    row(inactive,         "inactive processes");
    row(ticks.idle,       "idle cpu ticks");
    row(ticks.active,     "active cpu ticks");
    row(ticks.total,      "total cpu ticks");
    row(mm.numPagedIn(),  "num paged in");
    row(mm.numPagedOut(), "num paged out");
}
