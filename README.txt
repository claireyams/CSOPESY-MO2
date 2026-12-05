CSOPESY Major Output 2 - Multitasking OS with Demand Paging
===========================================================
Group members:
  1. Chiu, Lance Kristoffer
  2. Ramirez, Diana Angela
  3. Yamsuan, Rhian Claire
  4. Ke, Xan Luo

Entry file (main function): src/main.cpp

BUILD
  Run this from the project root (the folder containing config.txt):
  g++ -std=c++17 -O2 -static -pthread src/*.cpp -o csopesy
  ./csopesy          (Windows PowerShell: .\csopesy.exe)

  Keep -static. On some MinGW-w64 installs, building without it gives an exe that
  crashes on "initialize" (when the scheduler thread starts) because the threading
  runtime DLL fails to load.

RUN
  Type "initialize" first (reads config.txt). Until then, only "clear" and "exit" work.
  Main menu commands:
    screen -s <name> <memory_size>                     create a process and open its screen
    screen -c <name> <memory_size> "<instructions>"    create a process with your own instructions
    screen -r <name>                                   open a running process's screen
    screen -ls                                         list running and finished processes
    scheduler-start / scheduler-stop                   start or stop generating processes
                                                       ("scheduler-test" also works as scheduler-start)
    report-util                                        write the screen -ls report to csopesy-log.txt
    process-smi                                        summary of memory use per process
    vmstat                                             memory, CPU tick and paging counters
    clear, exit
  Inside a process screen: "process-smi" shows its logs and progress, "exit" goes back.

CONFIG FILE (config.txt, one "<parameter> <value>" per line, read by "initialize")
  num-cpu             [1, 128]
  scheduler           "fcfs" or "rr"
  quantum-cycles      [1, 2^32]   (rr only; ignored under fcfs, where 0 is also accepted)
  batch-process-freq  [1, 2^32]   (scheduler-start: new process every N CPU cycles)
  min-ins / max-ins   [1, 2^32]   (min-ins must be <= max-ins)
  delays-per-exec     [0, 2^32]   (CPU cycles each instruction takes, busy-waiting on the core;
                                   0 and 1 both mean one instruction per cycle;
                                   "delay-per-exec" also accepted)
  max-overall-mem     power of 2 in [2, 1048576]  (total physical memory in bytes)
  mem-per-frame       power of 2 in [2, 1048576]  (frame size = page size; must be <= max-overall-mem)
  min-mem-per-proc    power of 2 in [2, 1048576]  (memory range for scheduler-start processes;
  max-mem-per-proc    power of 2 in [2, 1048576]   min must be <= max)
  Rules: every parameter is required; lines starting with # and blank lines are ignored.
  Missing or unknown keys, non-numeric / negative values and out-of-range values make
  "initialize" fail with a message (the emulator stays uninitialized).

PROCESS MEMORY
  Memory sizes for screen -s / screen -c must be a power of 2 in [64, 65536] (or within the
  config's min-mem-per-proc..max-mem-per-proc), otherwise the console prints "invalid memory
  allocation". If screen -c is given no size, it uses min-mem-per-proc, doubled as needed so
  every READ/WRITE address in the program fits (up to 65536).
  Each process has its own address space [0, memory_size):
    0x00 - 0x3F     symbol table (64 bytes = up to 32 uint16 variables, 2 bytes each)
    0x40 and up     data, used by READ / WRITE
  READ or WRITE outside [0, memory_size) shuts the process down with a memory access
  violation; "screen -r <name>" then shows the time and the invalid address.

INSTRUCTIONS (screen -c takes 1-50 of them, separated by ';')
  DECLARE var value         ADD dest a b         SUBTRACT dest a b
  READ var 0xADDR           WRITE 0xADDR value   SLEEP ticks
  PRINT("text" + var)       FOR([ins; ins], n)
  SLEEP gives up the CPU: the core runs another process while the sleeper waits
  ("Sleeping" in screen -ls), and the sleeper rejoins the ready queue afterwards.
  A scheduler-start / scheduler-test process larger than max-overall-mem is never
  loaded, so it waits in the ready queue and never runs.
  Example:
    screen -c process2 4096 "DECLARE varA 10; DECLARE varB 5; ADD varA varA varB; WRITE 0x500 varA; READ varC 0x500; PRINT(\"Result: \" + varC)"

DEMAND PAGING AND BACKING STORE
  A process gets an empty page table when it is first given a CPU. A page is loaded into a
  frame only when an instruction touches it (page fault), and the instruction is retried.
  When no frame is free, the oldest loaded page (FIFO) is moved to the backing store.
  A process needs its first page (the symbol table segment) in a frame to run. Every
  process on a CPU core keeps at least one frame: other processes may only take its
  frames beyond the first, while a process may always evict its own pages. If no page
  can be evicted, the process gives up its core and waits in the ready queue, so it
  runs again once memory is free.
  The backing store is csopesy-backing-store.txt in the working folder. It is cleared on
  "initialize" and updated every CPU tick, one page per line:
    pid=<pid> page=<page> : <bytes in hex>

PROCESS NAMES
  Names are case-sensitive and unique for the whole session (running OR finished).
  scheduler-start names processes p01, p02, ... and skips names already in use.
