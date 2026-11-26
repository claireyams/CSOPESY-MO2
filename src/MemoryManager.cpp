// OWNER: Member 4 (Memory Manager / Backing Store)
#include "MemoryManager.h"
#include <fstream>
#include <iomanip>

static const char* BACKING_STORE_FILE = "csopesy-backing-store.txt";

void MemoryManager::init(const Config& cfg) {
    std::lock_guard<std::recursive_mutex> lk(mtx);
    totalMem  = cfg.maxOverallMem;
    frameSize = cfg.memPerFrame;
    physical.assign(totalMem, 0);
    frames.assign(cfg.numFrames(), Frame{});
    fifo.clear(); pageTables.clear(); procSize.clear(); backingStore.clear();
    pagedIn = pagedOut = 0;
    writeBackingStoreFile();            // start with an empty file
}

bool MemoryManager::allocate(int pid, uint32_t memSize) {
    std::lock_guard<std::recursive_mutex> lk(mtx);
    uint32_t numPages = (memSize + frameSize - 1) / frameSize;
    pageTables[pid] = std::vector<PTE>(numPages);
    procSize[pid] = memSize;
    return true;
}

void MemoryManager::release(int pid) {
    std::lock_guard<std::recursive_mutex> lk(mtx);
    // TODO(Member 4):
    //  - for each present page of pid: clear its frame (pid=-1), remove from fifo
    //  - erase pid's entries from backingStore, then writeBackingStoreFile()
    pageTables.erase(pid);
    procSize.erase(pid);
}

bool MemoryManager::translate(int pid, uint32_t addr, uint32_t& physAddr, MemResult& res) {
    auto it = procSize.find(pid);
    if (it == procSize.end() || addr >= it->second) { res = MemResult::VIOLATION; return false; }
    uint32_t page = addr / frameSize, offset = addr % frameSize;
    PTE& pte = pageTables[pid][page];
    if (!pte.present) { res = MemResult::PAGE_FAULT; return false; }
    physAddr = pte.frame * frameSize + offset;
    res = MemResult::OK;
    return true;
}

MemResult MemoryManager::read16(int pid, uint32_t addr, uint16_t& out) {
    std::lock_guard<std::recursive_mutex> lk(mtx);
    // TODO(Member 4): a uint16 is 2 bytes (addr and addr+1). Both must be valid
    //  (addr+1 < memSize) and both pages resident. Read little-endian:
    //  out = physical[p0] | (physical[p1] << 8)
    (void)addr; out = 0;
    return MemResult::OK;
}

MemResult MemoryManager::write16(int pid, uint32_t addr, uint16_t value) {
    std::lock_guard<std::recursive_mutex> lk(mtx);
    // TODO(Member 4): same checks as read16, write both bytes, mark PTE dirty.
    (void)pid; (void)addr; (void)value;
    return MemResult::OK;
}

void MemoryManager::handlePageFault(int pid, uint32_t addr) {
    std::lock_guard<std::recursive_mutex> lk(mtx);
    // TODO(Member 4):
    //  1. page = addr / frameSize
    //  2. f = findFreeFrame(); if (f < 0) f = evictVictim();
    //  3. if backingStore has (pid,page): copy bytes into frame, erase entry,
    //     writeBackingStoreFile(); else zero-fill the frame
    //  4. update frames[f], PTE (present=true, frame=f), fifo.push_back(f)
    //  5. ++pagedIn
    (void)pid; (void)addr;
}

int MemoryManager::findFreeFrame() {
    for (size_t i = 0; i < frames.size(); ++i)
        if (frames[i].pid == -1) return (int)i;
    return -1;
}

int MemoryManager::evictVictim() {
    // TODO(Member 4): FIFO replacement (or LRU if you want):
    //  - f = fifo.front(); fifo.pop_front()
    //  - copy frame bytes to backingStore[{owner,page}], writeBackingStoreFile()
    //  - owner's PTE.present = false; frames[f].pid = -1; ++pagedOut
    return 0;
}

void MemoryManager::writeBackingStoreFile() {
    // Format (one page per line):  pid page : b0 b1 b2 ... (hex)
    std::ofstream out(BACKING_STORE_FILE, std::ios::trunc);
    for (auto& [key, bytes] : backingStore) {
        out << "pid=" << key.first << " page=" << key.second << " :";
        for (uint8_t b : bytes) out << ' ' << std::hex << std::setw(2) << std::setfill('0') << (int)b;
        out << std::dec << '\n';
    }
}

uint32_t MemoryManager::usedMemory() {
    std::lock_guard<std::recursive_mutex> lk(mtx);
    uint32_t used = 0;
    for (auto& f : frames) if (f.pid != -1) used += frameSize;
    return used;
}

std::vector<ProcessMemInfo> MemoryManager::snapshot() {
    std::lock_guard<std::recursive_mutex> lk(mtx);
    std::vector<ProcessMemInfo> v;
    for (auto& [pid, pt] : pageTables) {
        uint32_t resident = 0;
        for (auto& pte : pt) if (pte.present) resident += frameSize;
        v.push_back({pid, resident, procSize[pid]});
    }
    return v;
}
