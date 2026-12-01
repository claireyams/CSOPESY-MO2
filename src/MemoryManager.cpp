// OWNER: Member 4 (Memory Manager / Backing Store)
#include "MemoryManager.h"
#include <algorithm>
#include <fstream>
#include <iomanip>

static const char* BACKING_STORE_FILE = "csopesy-backing-store.txt";

void MemoryManager::init(const Config& cfg) {
    std::lock_guard<std::recursive_mutex> lk(mtx);
    totalMem  = cfg.maxOverallMem;
    frameSize = cfg.memPerFrame;
    physical.assign(totalMem, 0);
    frames.assign(cfg.numFrames(), Frame{});
    fifo.clear(); pageTables.clear(); procSize.clear(); onCpu.clear(); residentPages.clear(); backingStore.clear();
    pagedIn = pagedOut = 0;
    writeBackingStoreFile();            // start with an empty file
    storeChanged = false;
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
    auto pt = pageTables.find(pid);
    if (pt != pageTables.end()) {
        for (auto& pte : pt->second) {
            if (!pte.present) continue;
            frames[pte.frame] = Frame{};
            fifo.erase(std::remove(fifo.begin(), fifo.end(), pte.frame), fifo.end());
        }
    }
    for (auto it = backingStore.lower_bound({pid, 0}); it != backingStore.end() && it->first.first == pid;) {
        it = backingStore.erase(it);
        storeChanged = true;
    }
    pageTables.erase(pid);
    procSize.erase(pid);
    onCpu.erase(pid);
    residentPages.erase(pid);
}

void MemoryManager::setOnCpu(int pid, bool on) {
    std::lock_guard<std::recursive_mutex> lk(mtx);
    if (on) onCpu.insert(pid); else onCpu.erase(pid);
}

MemResult MemoryManager::locate(int pid, uint32_t addr, uint32_t phys[2]) {
    auto it = procSize.find(pid);
    if (it == procSize.end() || (uint64_t)addr + 1 >= it->second) return MemResult::VIOLATION;
    const auto& pt = pageTables[pid];
    for (uint32_t i = 0; i < 2; ++i) {
        uint32_t a = addr + i;
        const PTE& pte = pt[a / frameSize];
        if (!pte.present) return MemResult::PAGE_FAULT;
        phys[i] = (uint32_t)pte.frame * frameSize + a % frameSize;
    }
    return MemResult::OK;
}

MemResult MemoryManager::read16(int pid, uint32_t addr, uint16_t& out) {
    std::lock_guard<std::recursive_mutex> lk(mtx);
    uint32_t phys[2];
    MemResult r = locate(pid, addr, phys);
    if (r == MemResult::OK) out = (uint16_t)(physical[phys[0]] | (physical[phys[1]] << 8));
    return r;
}

MemResult MemoryManager::write16(int pid, uint32_t addr, uint16_t value) {
    std::lock_guard<std::recursive_mutex> lk(mtx);
    uint32_t phys[2];
    MemResult r = locate(pid, addr, phys);
    if (r != MemResult::OK) return r;
    physical[phys[0]] = (uint8_t)(value & 0xFF);
    physical[phys[1]] = (uint8_t)(value >> 8);
    auto& pt = pageTables[pid];
    pt[addr / frameSize].dirty = true;
    pt[(addr + 1) / frameSize].dirty = true;
    return MemResult::OK;
}

bool MemoryManager::handlePageFault(int pid, uint32_t addr) {
    std::lock_guard<std::recursive_mutex> lk(mtx);
    auto it = procSize.find(pid);
    if (it == procSize.end() || (uint64_t)addr + 1 >= it->second) return true;   // retry reports the violation
    // A uint16 can straddle two pages; load both and never evict one to load the other.
    uint32_t first = addr / frameSize, last = (addr + 1) / frameSize;
    for (uint32_t page = first; page <= last; ++page) {
        if (pageTables[pid][page].present) continue;
        if (!loadPage(pid, page, page == first ? last : first)) return false;
    }
    return true;
}

bool MemoryManager::loadPage(int pid, uint32_t page, uint32_t keepPage) {
    int f = findFreeFrame();
    if (f < 0) f = evictVictim(pid, keepPage);
    if (f < 0) return false;            // no frame can be freed

    uint8_t* dst = &physical[(size_t)f * frameSize];
    auto bs = backingStore.find({pid, page});
    if (bs != backingStore.end()) {
        std::copy(bs->second.begin(), bs->second.end(), dst);
        backingStore.erase(bs);
        storeChanged = true;
    } else {
        std::fill(dst, dst + frameSize, 0);
    }

    frames[f] = Frame{pid, page};
    PTE& pte = pageTables[pid][page];
    pte.present = true;
    pte.frame = f;
    pte.dirty = false;
    fifo.push_back(f);
    ++residentPages[pid];
    ++pagedIn;
    return true;
}

int MemoryManager::findFreeFrame() {
    for (size_t i = 0; i < frames.size(); ++i)
        if (frames[i].pid == -1) return (int)i;
    return -1;
}

// FIFO replacement: the oldest loaded frame is written to the backing store.
// A process running on another core keeps its last frame, so it can still run.
int MemoryManager::evictVictim(int pid, uint32_t keepPage) {
    for (auto it = fifo.begin(); it != fifo.end(); ++it) {
        int f = *it;
        if (frames[f].pid == pid && frames[f].page == keepPage) continue;
        int owner = frames[f].pid;
        if (owner != pid && onCpu.count(owner) && residentPages[owner] <= 1) continue;
        fifo.erase(it);

        Frame victim = frames[f];
        const uint8_t* src = &physical[(size_t)f * frameSize];
        backingStore[{victim.pid, victim.page}].assign(src, src + frameSize);
        storeChanged = true;

        PTE& pte = pageTables[victim.pid][victim.page];
        pte.present = false;
        pte.frame = -1;
        pte.dirty = false;
        frames[f] = Frame{};
        --residentPages[victim.pid];
        ++pagedOut;
        return f;
    }
    return -1;
}

void MemoryManager::flushBackingStore() {
    std::lock_guard<std::recursive_mutex> lk(mtx);
    if (!storeChanged) return;
    writeBackingStoreFile();
    storeChanged = false;
}

void MemoryManager::writeBackingStoreFile() {
    // Format (one page per line):  pid=<pid> page=<page> : b0 b1 b2 ... (hex)
    std::ofstream out(BACKING_STORE_FILE, std::ios::trunc);
    for (auto& [key, bytes] : backingStore) {
        out << "pid=" << key.first << " page=" << key.second << " :";
        for (uint8_t b : bytes) out << ' ' << std::hex << std::setw(2) << std::setfill('0') << (int)b;
        out << std::dec << std::setfill(' ') << '\n';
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
