CSOPESY MO2 - Multitasking OS
=============================
Members: Lance Kristoffer Chiu, Xan Luo Ke, Diana Angela Ramirez, Rhian Claire Yamsuan

BUILD & RUN
  g++ -std=c++17 -O2 -pthread src/*.cpp -o csopesy
  ./csopesy            (Windows: csopesy.exe)
Entry point: src/main.cpp  (main() -> Console::run())
config.txt must be in the working directory. Run "initialize" first.

COMMANDS
  initialize, screen -s/-c/-r/-ls, scheduler-start/stop, report-util,
  process-smi, vmstat, clear, exit.

ARCHITECTURE
  Console ──> Scheduler ──(each tick, each core)──> Process::step()
                                                     │ every var/READ/WRITE
                                                     v
                                              MemoryManager
                                       read16/write16 -> OK | PAGE_FAULT | VIOLATION
                                       PAGE_FAULT -> handlePageFault() -> retry access
                                       evict (FIFO) -> csopesy-backing-store.txt

  Process virtual memory: [0, memSize)
    [0, 64)       symbol table (32 uint16 vars, 2 bytes each)
    [64, memSize) data, READ/WRITE targets. addr >= memSize -> access violation

TASK SPLIT
  Member 1 - Console & Config   (Console.*, Config.*, main.cpp)
    - Config range validation; MO1 header/screen -ls format
    - process-smi + vmstat layout matching the spec mockups
    - screen -c edge cases (quotes, \" escapes, missing size)
    - PPT: command recognition

  Member 2 - Scheduler          (Scheduler.*)
    - Port MO1 FCFS / RR (quantum preemption) into clockLoop()
    - Batch generation: random instr count + random power-of-2 memory
    - mm.allocate() on first dispatch, mm.release() on finish/crash
    - Accurate idle/active/total tick counts
    - PPT: scheduler implementation

  Member 3 - Process & Instructions  (Process.*, Instruction.*)
    - Port MO1 instructions; implement DECLARE/ADD/SUBTRACT/SLEEP using
      memory-backed variables (symbol table), uint16 clamping, 32-var limit
    - READ / WRITE with hex addresses; violation time + address
    - parseInstructions() for screen -c (1-50, semicolon-separated)
    - Random generator now includes READ/WRITE
    - PPT: process + memory representation / addressing

  Member 4 - Memory Manager     (MemoryManager.*)
    - read16/write16 (2 bytes, little-endian, bounds + residency checks)
    - handlePageFault, findFreeFrame, evictVictim (FIFO)
    - Backing store file kept in sync; paged in/out counters; release()
    - PPT: demand paging + backing store

QUIZ TIPS
  - Test with tiny memory (max-overall-mem 256, mem-per-frame 64) to force
    page faults and see paged in/out move in vmstat.
  - Test: screen -c bad 64 "WRITE 0x500 1"  -> should crash, then screen -r bad
