#pragma once

#include <map>
#include <string>
#include <vector>

class Source {
public:
    // TI's #pragma CODE_SECTION(function, "section") on the C6747 (1.29): each function the file names and the section its
    // code goes into, as the preprocessor read them - the backend opens that section for it in place of .text.
    std::map<std::string, std::string> codeSections;
    struct Line {
        int file;
        int line;
    };

    Source(std::string name, std::string text);
    Source(std::string name, std::string text, std::vector<std::string> files,
           std::vector<Line> lines);

    const std::string &text() const { return text_; }
    const char *begin() const { return text_.c_str(); }

    struct Place {
        int file;
        int line;
        int column;
    };
    Place locate(std::size_t pos) const;

    const std::vector<std::string> &files() const { return files_; }

    static Source fromFile(const std::string &path);

    [[noreturn]] void fail(std::size_t pos, const std::string &message) const;
    // A warning (1.12): said as an error is, `file:line:col: warning: ...` with the line and a caret, and the
    // compilation goes on. warnings() counts them for the closing line.
    void warn(std::size_t pos, const std::string &message) const;
    static int warnings();

private:
    std::string report(std::size_t pos, const char *kind, const std::string &message) const;
    std::string name_;
    std::string text_;
    std::vector<std::string> files_;
    std::vector<Line> lines_;

    mutable std::vector<std::size_t> lineStarts_;
    void indexLines() const;

    void lineAt(std::size_t pos, int *line, std::size_t *start) const;
};
