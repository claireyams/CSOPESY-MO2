// OWNER: Member 3 (Process / Instructions)
#pragma once
#include <cstdint>
#include <random>
#include <string>
#include <vector>

enum class OpType { PRINT, DECLARE, ADD, SUBTRACT, SLEEP, FOR, READ, WRITE };

// args meaning per op:
//   PRINT    {msg, [varName]}         PRINT("Result: " + varC)
//   DECLARE  {var, value}
//   ADD/SUB  {dest, op1, op2}         op1/op2 = var name or literal
//   SLEEP    {ticks}
//   FOR      {repeats} + body          (flattened before execution, see Process)
//   READ     {var, hexAddr}            READ my_var 0x1000
//   WRITE    {hexAddr, valueOrVar}     WRITE 0x500 varA
struct Instruction {
    OpType op;
    std::vector<std::string> args;
    std::vector<Instruction> body;     // FOR only
};

// For "screen -c": parse a semicolon-separated string (1-50 instructions).
// Returns false + err on syntax error or if count is outside [1, 50].
bool parseInstructions(const std::string& src, std::vector<Instruction>& out, std::string& err);

// For "scheduler-start": random program incl. READ/WRITE within [0, memSize).
std::vector<Instruction> generateRandomInstructions(uint64_t count, uint32_t memSize,
                                                    const std::string& procName, std::mt19937& rng);

std::string toString(const Instruction& ins);   // for logs / debugging
