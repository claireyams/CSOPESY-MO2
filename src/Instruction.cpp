// OWNER: Member 3 (Process / Instructions)
#include "Instruction.h"
#include <sstream>

static std::string trim(const std::string& s) {
    size_t a = s.find_first_not_of(" \t"), b = s.find_last_not_of(" \t");
    return a == std::string::npos ? "" : s.substr(a, b - a + 1);
}

bool parseInstructions(const std::string& src, std::vector<Instruction>& out, std::string& err) {
    out.clear();
    std::stringstream ss(src);
    std::string part;
    while (std::getline(ss, part, ';')) {
        part = trim(part);
        if (part.empty()) continue;
        // TODO(Member 3): parse each instruction.
        //  - "DECLARE varA 10", "ADD varA varA varB", "SUBTRACT x y 3", "SLEEP 5"
        //  - "READ varC 0x500", "WRITE 0x500 varA"
        //  - PRINT("Result: " + varC)   <- handle the \" escaped quotes from the console
        //  - (optional) FOR([...], n)
        //  Unknown opcode -> err = "invalid command"; return false;
        std::istringstream ps(part);
        std::string op; ps >> op;
        Instruction ins{OpType::PRINT, {part}, {}};   // placeholder
        out.push_back(ins);
    }
    if (out.empty() || out.size() > 50) { err = "invalid command"; return false; }
    return true;
}

std::vector<Instruction> generateRandomInstructions(uint64_t count, uint32_t memSize,
                                                    const std::string& procName, std::mt19937& rng) {
    std::vector<Instruction> prog;
    // TODO(Member 3): reuse your MO1 generator, then add READ/WRITE.
    //  - Random address must be in [0, memSize-2] for valid access.
    //    (Optionally allow rare out-of-range addresses to demo access violations.)
    //  - Format addresses as hex strings, e.g. "0x1F40".
    //  - Keep variable count <= 32 (symbol table limit).
    std::uniform_int_distribution<uint32_t> addrDist(64, memSize > 66 ? memSize - 2 : 64);
    for (uint64_t i = 0; i < count; ++i) {
        prog.push_back({OpType::PRINT, {"Hello world from " + procName + "!"}, {}});
    }
    (void)addrDist;
    return prog;
}

std::string toString(const Instruction& ins) {
    static const char* names[] = {"PRINT","DECLARE","ADD","SUBTRACT","SLEEP","FOR","READ","WRITE"};
    std::string s = names[(int)ins.op];
    for (auto& a : ins.args) s += " " + a;
    return s;
}
