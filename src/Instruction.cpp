#include "Instruction.h"
#include <algorithm>
#include <cctype>
#include <sstream>

// helper functions 
static std::string trim(const std::string& s) {
    size_t a = s.find_first_not_of(" \t\r\n"), b = s.find_last_not_of(" \t\r\n");
    return a == std::string::npos ? "" : s.substr(a, b - a + 1);
}

static std::string upper(std::string s) {
    for (auto& c : s) c = (char)std::toupper((unsigned char)c);
    return s;
}

bool isNumber(const std::string& s) {
    if (s.empty()) return false;
    size_t i = (s[0] == '-' || s[0] == '+') ? 1 : 0;
    if (i == s.size()) return false;
    for (; i < s.size(); ++i) if (!std::isdigit((unsigned char)s[i])) return false;
    return true;
}

bool isHexAddr(const std::string& s) {
    if (s.size() < 3 || s[0] != '0' || (s[1] != 'x' && s[1] != 'X')) return false;
    for (size_t i = 2; i < s.size(); ++i) if (!std::isxdigit((unsigned char)s[i])) return false;
    return true;
}

static bool isIdent(const std::string& s) {
    if (s.empty() || !(std::isalpha((unsigned char)s[0]) || s[0] == '_')) return false;
    for (char c : s) if (!(std::isalnum((unsigned char)c) || c == '_')) return false;
    return true;
}

static bool isOperand(const std::string& s) { return isNumber(s) || isIdent(s); }

// split on any char in `delims`, ignoring delimiters inside "quotes", (), [].
static std::vector<std::string> splitTopLevel(const std::string& s, const std::string& delims) {
    std::vector<std::string> parts;
    std::string cur;
    int depth = 0;
    bool inStr = false;
    for (size_t i = 0; i < s.size(); ++i) {
        char c = s[i];
        if (c == '\\' && i + 1 < s.size() && s[i + 1] == '"') { cur += "\\\""; ++i; continue; }
        if (c == '"') inStr = !inStr;
        if (!inStr) {
            if (c == '(' || c == '[') ++depth;
            else if (c == ')' || c == ']') --depth;
            else if (depth == 0 && delims.find(c) != std::string::npos) {
                parts.push_back(trim(cur)); cur.clear(); continue;
            }
        }
        cur += c;
    }
    parts.push_back(trim(cur));
    parts.erase(std::remove(parts.begin(), parts.end(), std::string()), parts.end());
    return parts;
}

// each part is either a quoted literal (kept with quotes) or a var name.
static bool parsePrint(const std::string& inner, Instruction& ins, std::string& err) {
    std::string s;                                   
    for (size_t i = 0; i < inner.size(); ++i) {
        if (inner[i] == '\\' && i + 1 < inner.size() && inner[i + 1] == '"') { s += '"'; ++i; }
        else s += inner[i];
    }
    for (auto& part : splitTopLevel(s, "+")) {
        if (part.size() >= 2 && part.front() == '"' && part.back() == '"') ins.args.push_back(part);
        else if (isIdent(part)) ins.args.push_back(part);
        else { err = "invalid command"; return false; }
    }
    return true;
}

static bool parseOne(const std::string& raw, Instruction& ins, std::string& err);

// Upper bound on a program's size once FOR loops are unrolled.
static constexpr uint64_t MAX_UNROLLED = 100000;

// FOR repeat count: plain digits, at most 6 of them.
static bool isRepeatCount(const std::string& s) {
    if (s.empty() || s.size() > 6) return false;
    for (char c : s) if (!std::isdigit((unsigned char)c)) return false;
    return true;
}

// Instruction count after unrolling FOR loops, capped at MAX_UNROLLED + 1.
static uint64_t unrolledSize(const std::vector<Instruction>& prog) {
    uint64_t n = 0;
    for (auto& ins : prog) {
        if (ins.op == OpType::FOR) n += unrolledSize(ins.body) * std::stoull(ins.args[0]);
        else ++n;
        if (n > MAX_UNROLLED) return MAX_UNROLLED + 1;
    }
    return n;
}

// FOR([ins; ins; ...], n)   body may use ';' or ',' as separators
static bool parseFor(const std::string& inner, Instruction& ins, std::string& err) {
    auto parts = splitTopLevel(inner, ",");
    if (parts.size() != 2) { err = "invalid command"; return false; }
    std::string body = parts[0];
    if (body.size() < 2 || body.front() != '[' || body.back() != ']' || !isRepeatCount(parts[1])) {
        err = "invalid command"; return false;
    }
    ins.args = {parts[1]};
    for (auto& b : splitTopLevel(body.substr(1, body.size() - 2), ";,")) {
        Instruction child;
        if (!parseOne(b, child, err)) return false;
        ins.body.push_back(child);
    }
    return true;
}

static bool parseOne(const std::string& raw, Instruction& ins, std::string& err) {
    std::string s = trim(raw);
    err = "invalid command";
    size_t opEnd = s.find_first_of(" (");
    std::string op = upper(s.substr(0, opEnd));
    std::string rest = opEnd == std::string::npos ? "" : trim(s.substr(opEnd));

    if (op == "PRINT" || op == "FOR") {
        if (rest.size() < 2 || rest.front() != '(' || rest.back() != ')') return false;
        std::string inner = rest.substr(1, rest.size() - 2);
        ins.op = (op == "PRINT") ? OpType::PRINT : OpType::FOR;
        return op == "PRINT" ? parsePrint(inner, ins, err) : parseFor(inner, ins, err);
    }

    // accept both "ADD a b c" and "ADD(a, b, c)"
    for (auto& c : rest) if (c == '(' || c == ')' || c == ',') c = ' ';
    std::istringstream is(rest);
    std::vector<std::string> a; std::string w;
    while (is >> w) a.push_back(w);

    if (op == "DECLARE" && a.size() == 2 && isIdent(a[0]) && isNumber(a[1]))           ins.op = OpType::DECLARE;
    else if (op == "ADD" && a.size() == 3 && isIdent(a[0]) && isOperand(a[1]) && isOperand(a[2])) ins.op = OpType::ADD;
    else if (op == "SUBTRACT" && a.size() == 3 && isIdent(a[0]) && isOperand(a[1]) && isOperand(a[2])) ins.op = OpType::SUBTRACT;
    else if (op == "SLEEP" && a.size() == 1 && isNumber(a[0]))                          ins.op = OpType::SLEEP;
    else if (op == "READ" && a.size() == 2 && isIdent(a[0]) && isHexAddr(a[1]))         ins.op = OpType::READ;
    else if (op == "WRITE" && a.size() == 2 && isHexAddr(a[0]) && isOperand(a[1]))      ins.op = OpType::WRITE;
    else return false;

    ins.args = a;
    return true;
}

bool parseInstructions(const std::string& src, std::vector<Instruction>& out, std::string& err) {
    out.clear();
    for (auto& part : splitTopLevel(src, ";")) {
        Instruction ins;
        if (!parseOne(part, ins, err)) { out.clear(); return false; }
        out.push_back(ins);
    }
    if (out.empty() || out.size() > 50 || unrolledSize(out) > MAX_UNROLLED) {
        err = "invalid command"; out.clear(); return false;
    }
    return true;
}

// random program generator (scheduler-start / screen -s
static constexpr double VIOLATION_CHANCE = 0.0;

static std::string toHex(uint32_t v) {
    std::ostringstream os; os << "0x" << std::uppercase << std::hex << v;
    return os.str();
}

static void genBlock(uint64_t budget, int depth, uint32_t memSize, const std::string& procName,
                     std::mt19937& rng, std::vector<Instruction>& out, uint64_t& used) {
    static const char* vars[] = {"x", "y", "z", "a", "b", "c", "d", "e"};   // well under 32
    std::uniform_int_distribution<int> opDist(0, 7), varDist(0, 7), valDist(0, 500), sleepDist(1, 5);
    std::uniform_real_distribution<double> chance(0.0, 1.0);

    // valid, even-aligned address in [64, memSize-2]; falls back to the symbol table region if the process only has 64 bytes.
    auto randAddr = [&]() -> std::string {
        if (chance(rng) < VIOLATION_CHANCE) return toHex(memSize + 2 * (uint32_t)valDist(rng));
        uint32_t lo = memSize > 66 ? 64 : 0, hi = memSize - 2;
        uint32_t v = std::uniform_int_distribution<uint32_t>(lo / 2, hi / 2)(rng) * 2;
        return toHex(v);
    };
    auto var = [&]() { return std::string(vars[varDist(rng)]); };
    auto operand = [&]() { return chance(rng) < 0.5 ? var() : std::to_string(valDist(rng)); };

    while (used < budget) {
        int k = opDist(rng);
        Instruction ins;
        if (k == 7 && depth < 3 && budget - used >= 4) { // FOR, max 3 levels deep
            uint64_t reps = std::uniform_int_distribution<uint64_t>(2, 3)(rng);
            uint64_t bodyBudget = std::max<uint64_t>(1, std::min<uint64_t>(3, (budget - used) / reps));
            uint64_t bodyUsed = 0;
            ins.op = OpType::FOR;
            ins.args = {std::to_string(reps)};
            genBlock(bodyBudget, depth + 1, memSize, procName, rng, ins.body, bodyUsed);
            used += bodyUsed * reps; // counts unrolled size
            out.push_back(ins);
            continue;
        }
        switch (k) {
        case 0: ins = {OpType::PRINT, {"\"Hello world from " + procName + "!\""}, {}}; break;
        case 1: ins = {OpType::DECLARE, {var(), std::to_string(valDist(rng))}, {}}; break;
        case 2: ins = {OpType::ADD, {var(), operand(), operand()}, {}}; break;
        case 3: ins = {OpType::SUBTRACT, {var(), operand(), operand()}, {}}; break;
        case 4: ins = {OpType::SLEEP, {std::to_string(sleepDist(rng))}, {}}; break;
        case 5: ins = {OpType::READ, {var(), randAddr()}, {}}; break;
        default: ins = {OpType::WRITE, {randAddr(), operand()}, {}}; break;
        }
        out.push_back(ins);
        ++used;
    }
}

std::vector<Instruction> generateRandomInstructions(uint64_t count, uint32_t memSize,
                                                    const std::string& procName, std::mt19937& rng) {
    std::vector<Instruction> prog;
    uint64_t used = 0;
    genBlock(count, 0, memSize, procName, rng, prog, used);
    return prog;
}

std::string toString(const Instruction& ins) {
    static const char* names[] = {"PRINT","DECLARE","ADD","SUBTRACT","SLEEP","FOR","READ","WRITE"};
    std::string s = names[(int)ins.op];
    if (ins.op == OpType::PRINT) {
        s += "(";
        for (size_t i = 0; i < ins.args.size(); ++i) s += (i ? " + " : "") + ins.args[i];
        return s + ")";
    }
    if (ins.op == OpType::FOR) {
        s += "([";
        for (size_t i = 0; i < ins.body.size(); ++i) s += (i ? "; " : "") + toString(ins.body[i]);
        return s + "], " + ins.args[0] + ")";
    }
    for (auto& a : ins.args) s += " " + a;
    return s;
}