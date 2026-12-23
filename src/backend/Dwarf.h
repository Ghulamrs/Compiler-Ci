#pragma once

#include "../Ast.h"
#include "../Type.h"

#include <string>
#include <vector>

struct DwarfBlock {
    int parent;
    std::string begin;
    std::string end;
};

struct DwarfFunction {
    std::string name;
    std::string begin;
    std::string end;
    int file;
    int line;
    bool external;
    const Type *returns;
    const std::vector<Local> *locals;

    std::vector<DwarfBlock> blocks;

    // For CodeView (CodeView.h): the symbol, the labels after the prologue and
    // after the code, the bytes the prologue allocates, and whether `...` ends the parameters.
    std::string symbol;
    std::string prologEnd;
    std::string bodyStart;     // after the parameters' stores: CodeView's DbgStart, where it is not empty (1.23)
    std::string codeEnd;
    int frameSize = 0;
    bool variadic = false;
    // **Locals in registers** (1.30): how far below rbp's own displacements the frame's slots lie (the registers
    // pushed under rbp), and each local a register holds for the whole function, by its slot - CodeView's S_LOCAL
    // and S_DEFRANGE_REGISTER from the body's start to the code's end, DWARF's DW_OP_reg.
    int frameBias = 0;
    struct RegisterLocal { int offset; std::string reg; };
    std::vector<RegisterLocal> registers;
};

struct DwarfGlobal {
    std::string name;
    std::string symbol;
    const Type *type;
    bool external;
    int enumType = -1;
};

struct DwarfSpelling {
    const char *abbrev;
    const char *info;

    const char *line;

    bool offsetsAreLabels;
    int frameBaseReg;
    const char *symbolPrefix;
};

extern const DwarfSpelling kElfDwarf;
extern const DwarfSpelling kMachODwarf;

void writeDwarf(std::string &out, const DwarfSpelling &sp, const Target &target,
                const std::string &file, const std::string &compDir,
                const std::vector<DwarfFunction> &fns,
                const std::vector<DwarfGlobal> &globals);
