// OWNER: Member 4 (Memory Manager / Backing Store)
//
// Demand paging:
//   - allocate() only creates an EMPTY page table (no frames yet).
//   - read16()/write16() return PAGE_FAULT if the page isn't resident.
//   - The caller (Process::step) then calls handlePageFault() and retries.
//   - handlePageFault() takes a free frame, or evicts a victim (FIFO by default)
//     to "csopesy-backing-store.txt", then loads the page (from backing store
//     if it was evicted before, else zero-filled).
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

    // Little-endian uint16 at virtual address addr.
    MemResult read16 (int pid, uint32_t addr, uint16_t& out);
    MemResult write16(int pid, uint32_t addr, uint16_t value);

    // Bring the page containing addr into a frame (evict if needed).
    void handlePageFault(int pid, uint32_t addr);

    // ---- stats for vmstat / process-smi ----
    uint32_t totalMemory() const { return totalMem; }
    uint32_t usedMemory();
    uint32_t freeMemory() { return totalMem - usedMemory(); }
    uint64_t numPagedIn()  const { return pagedIn; }
    uint64_t numPagedOut() const { return pagedOut; }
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

    // (pid, page) -> page bytes. Mirrored to the text file.
    std::map<std::pair<int, uint32_t>, std::vector<uint8_t>> backingStore;

    uint64_t pagedIn = 0, pagedOut = 0;
    std::recursive_mutex mtx;

    int  findFreeFrame();
    int  evictVictim();                 // returns freed frame index
    void writeBackingStoreFile();       // dump backingStore to csopesy-backing-store.txt
    bool translate(int pid, uint32_t addr, uint32_t& physAddr, MemResult& res);
};
