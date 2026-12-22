#pragma once

#include "Source.h"

#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

class Preprocessor {
public:

    explicit Preprocessor(std::string path, std::vector<std::string> searchPath = {},
                          std::vector<std::pair<std::string, std::string> > predefined = {})
        : path_(std::move(path)), searchPath_(std::move(searchPath)),
          predefined_(std::move(predefined)) {}

    Source run();

    // the compiler's own header folders: a macro of theirs defined again is said as the library's (1.14)
    Preprocessor &systemDirectories(const std::vector<std::string> &dirs) { systemDirs_ = dirs; return *this; }

private:
    struct Macro {
        std::string body;
        bool functionLike = false;
        bool variadic = false;
        std::vector<std::string> params;
        int file = 0;
        int line = 0;
    };

    struct Cond {
        bool active;
        bool taken;
        bool seenElse;
    };

    std::string path_;
    std::vector<std::string> searchPath_;
    std::vector<std::string> systemDirs_;
    bool inSystemDirectory(int file) const;
    void defineMacro(const std::string &name, Macro m, int fileIndex, int lineNo, const std::string &line, std::size_t column);
    std::vector<std::pair<std::string, std::string> > predefined_;
    std::unordered_map<std::string, Macro> macros_;

    std::string out_;
    std::map<std::string, std::string> codeSections_;    // #pragma CODE_SECTION on the C6747 (1.29): function -> section
    std::vector<std::string> files_;
    std::vector<Source::Line> lines_;

    std::vector<Cond> conds_;
    bool inBlockComment_ = false;
    int depth_ = 0;

    int physLine_ = 0;
    int lineDelta_ = 0;
    int fileOverride_ = -1;

    bool emitting() const;

    void processFile(const std::string &path, int fileIndex);
    void directive(const std::string &line, int fileIndex, int lineNo);
    void emitLine(const std::string &text, int fileIndex, int lineNo);

    std::string expandLine(const std::string &line, int fileIndex, int lineNo);
    std::string expandText(const std::string &s, std::vector<std::string> &busy,
                           int fileIndex, int lineNo, bool trackComments);
    std::vector<std::string> collectArgs(const std::string &s, std::size_t &i,
                                         const std::string &name,
                                         int fileIndex, int lineNo);
    std::string substitute(const Macro &m, const std::vector<std::string> &args,
                           std::vector<std::string> &busy, int fileIndex, int lineNo);
    static std::string stringify(const std::string &arg);
    bool hasOpenCall(const std::string &s) const;

    std::string reportLine_;

    long long evalCondition(const std::string &expr, int fileIndex, int lineNo,
                       const std::string &line);
    std::string resolveDefined(const std::string &expr, int fileIndex, int lineNo,
                               const std::string &line);
    bool parentEmitting() const;

    [[noreturn]] void fail(int fileIndex, int lineNo, const std::string &line,
                           std::size_t column, const std::string &message) const;
    void warn(int fileIndex, int lineNo, const std::string &line,
              std::size_t column, const std::string &message) const;     // the same place, and the compile goes on

    static std::string directoryOf(const std::string &path);

    std::string resolveInclude(const std::string &name, bool angled, int fileIndex,
                               std::vector<std::string> &tried) const;
};
