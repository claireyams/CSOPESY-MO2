// OWNER: Member 4 (Memory Manager / Backing Store)
//
// Demand paging:
//   - allocate() only creates an EMPTY page table (no frames yet).
//   - read16()/write16() return PAGE_FAULT if a page isn't resident.
//   - The caller (Process) then calls handlePageFault() and retries.
//   - handlePageFault() takes a free frame, or evicts a victim (FIFO) to
//     "csopesy-backing-store.txt", then loads the page (from the backing
//     store if it was evicted before, else zero-filled).
//
// Virtual address space of a process = [0, memSize).
//   [0, 64)        symbol table segment (32 uint16 vars)
//   [64, memSize)  rest of process memory (READ/WRITE targets)
#pragma once
#include "Config.h"
#include <cstdint>
#include <deque>
#include <map>
#include <mutex>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

enum class MemResult { OK, PAGE_FAULT, VIOLATION };

struct ProcessMemInfo {        // for process-smi
    int      pid;
    uint32_t residentBytes;    // pages currently in frames * frame size
    uint32_t totalBytes;       // requested memory size
};

class MemoryManager {
public:
    static MemoryManager& get() { static MemoryManager mm; return mm; }

    void init(const Config& cfg);

    bool allocate(int pid, uint32_t memSize);   // create page table
    void release(int pid);                      // free frames + backing store entries

    // Little-endian uint16 at virtual address addr (bytes addr and addr+1).
    MemResult read16 (int pid, uint32_t addr, uint16_t& out);
    MemResult write16(int pid, uint32_t addr, uint16_t value);

    // Bring the page(s) holding the uint16 at addr into frames (evict if needed).
    // Returns false if no frame could be freed: every frame is held by a process
    // that is running on another CPU core (see setOnCpu).
    bool handlePageFault(int pid, uint32_t addr);

    // The scheduler marks which processes are on a CPU core. Each of them keeps at
    // least one frame: another process may only take its frames beyond the first.
    // A process may always evict its own pages.
    void setOnCpu(int pid, bool on);

    // Rewrites csopesy-backing-store.txt if its contents changed. Called once per CPU tick.
    void flushBackingStore();

    // ---- stats for vmstat / process-smi ----
    uint32_t totalMemory() const { return totalMem; }
    uint32_t usedMemory();
    uint32_t freeMemory() { return totalMem - usedMemory(); }
    uint64_t numPagedIn()  { std::lock_guard<std::recursive_mutex> lk(mtx); return pagedIn; }
    uint64_t numPagedOut() { std::lock_guard<std::recursive_mutex> lk(mtx); return pagedOut; }
    std::vector<ProcessMemInfo> snapshot();

private:
    MemoryManager() = default;

    struct Frame { int pid = -1; uint32_t page = 0; };
    struct PTE   { bool present = false; int frame = -1; bool dirty = false; };

    uint32_t totalMem = 0, frameSize = 0;
    std::vector<uint8_t> physical;               // the emulated RAM
    std::vector<Frame>   frames;
    std::deque<int>      fifo;                   // frame indices in load order
    std::unordered_map<int, std::vector<PTE>> pageTables;
    std::unordered_map<int, uint32_t>         procSize;
    std::unordered_set<int>                   onCpu;     // pids currently on a core
    std::unordered_map<int, uint32_t>         residentPages;   // pid -> pages in frames

    // (pid, page) -> page bytes. Mirrored to the text file.
    std::map<std::pair<int, uint32_t>, std::vector<uint8_t>> backingStore;
    bool storeChanged = false;

    uint64_t pagedIn = 0, pagedOut = 0;
    std::recursive_mutex mtx;

    int  findFreeFrame();
    int  evictVictim(int pid, uint32_t keepPage);   // returns freed frame index, or -1
    bool loadPage(int pid, uint32_t page, uint32_t keepPage);   // false if no frame
    void writeBackingStoreFile();       // dump backingStore to csopesy-backing-store.txt
    // Checks a 2-byte access and resolves the physical address of both bytes.
    MemResult locate(int pid, uint32_t addr, uint32_t phys[2]);
};
