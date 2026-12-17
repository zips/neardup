// neardup command: remove near-duplicate lines or JSONL records.
#include <cstdlib>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <set>
#include <string>
#include <vector>

#include "neardup.hpp"

namespace {

const char* kUsage =
    "usage: neardup [options] [FILE]\n"
    "\n"
    "Reads FILE (or standard input), one document per line, and writes the lines\n"
    "that are not near-duplicates of an earlier line. The first of each group is kept.\n"
    "\n"
    "  --field NAME      lines are JSON objects; compare the text in this field\n"
    "  --threshold T     minimum Jaccard similarity, 0 to 1 (default 0.8)\n"
    "  --shingle N       words per shingle (default 5)\n"
    "  --dups            write the removed lines instead of the kept ones\n"
    "  --pairs           write each duplicate pair: line, line, similarity\n"
    "  --keep-bad        pass through JSON lines that cannot be read, instead of failing\n"
    "  --quiet           no summary on standard error\n"
    "  --version\n"
    "\n"
    "Blank lines are passed through and never compared. Line numbers start at 1.\n";

int usage_error(const std::string& message) {
    std::cerr << "neardup: " << message << "\n\n" << kUsage;
    return 2;
}

bool parse_number(const std::string& text, double& out) {
    char* end = nullptr;
    out = std::strtod(text.c_str(), &end);
    return !text.empty() && end && *end == '\0';
}

}  // namespace

int main(int argc, char** argv) {
    neardup::Options options;
    std::string field, path;
    bool dups = false, pairs = false, keep_bad = false, quiet = false;

    for (int i = 1; i < argc; i++) {
        std::string arg = argv[i];
        auto next = [&](std::string& out) {
            if (i + 1 >= argc) return false;
            out = argv[++i];
            return true;
        };
        std::string value;
        double number = 0;
        if (arg == "-h" || arg == "--help") {
            std::cout << kUsage;
            return 0;
        } else if (arg == "--version") {
            std::cout << "neardup " << neardup::kVersion << "\n";
            return 0;
        } else if (arg == "--field") {
            if (!next(field) || field.empty()) return usage_error("--field needs a name");
        } else if (arg == "--threshold") {
            if (!next(value) || !parse_number(value, number) || !(number > 0 && number <= 1))
                return usage_error("--threshold needs a number above 0 and at most 1");
            options.threshold = number;
        } else if (arg == "--shingle") {
            if (!next(value) || !parse_number(value, number) || number < 1 || number > 64 || number != static_cast<int>(number))
                return usage_error("--shingle needs a whole number from 1 to 64");
            options.shingle = static_cast<int>(number);
        } else if (arg == "--dups") {
            dups = true;
        } else if (arg == "--pairs") {
            pairs = true;
        } else if (arg == "--keep-bad") {
            keep_bad = true;
        } else if (arg == "--quiet") {
            quiet = true;
        } else if (arg.size() > 1 && arg[0] == '-') {
            return usage_error("unknown option " + arg);
        } else if (path.empty()) {
            path = arg;
        } else {
            return usage_error("only one FILE can be given");
        }
    }
    if (dups && pairs) return usage_error("--dups and --pairs cannot be used together");

    std::ifstream file;
    if (!path.empty() && path != "-") {
        file.open(path, std::ios::binary);
        if (!file) {
            std::cerr << "neardup: cannot open " << path << "\n";
            return 1;
        }
    }
    std::istream& in = path.empty() || path == "-" ? std::cin : file;

    std::vector<std::string> lines;
    std::vector<long> doc_of_line;   // index into the Index, or -1 for lines that are not compared
    std::vector<size_t> line_of_doc;
    neardup::Index index(options);
    std::string line;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        size_t number = lines.size() + 1;
        long doc = -1;
        if (line.find_first_not_of(" \t") != std::string::npos) {
            if (field.empty()) {
                doc = static_cast<long>(index.add(line));
            } else if (auto text = neardup::json_field(line, field)) {
                doc = static_cast<long>(index.add(*text));
            } else if (!keep_bad) {
                std::cerr << "neardup: line " << number << " is not a JSON object with a string \"" << field
                          << "\" field (use --keep-bad to pass such lines through)\n";
                return 1;
            }
        }
        if (doc >= 0) line_of_doc.push_back(number);
        doc_of_line.push_back(doc);
        lines.push_back(std::move(line));
    }

    if (pairs) {
        auto found = index.pairs();
        for (const auto& p : found)
            std::cout << line_of_doc[p.a] << '\t' << line_of_doc[p.b] << '\t' << std::fixed
                      << std::setprecision(3) << p.similarity << '\n';
        if (!quiet) std::cerr << "neardup: " << found.size() << " duplicate pairs among " << index.size() << " documents\n";
        return 0;
    }

    auto groups = index.groups();
    size_t removed = 0;
    std::set<size_t> roots;
    for (size_t i = 0; i < lines.size(); i++) {
        long doc = doc_of_line[i];
        bool duplicate = doc >= 0 && groups[static_cast<size_t>(doc)] != static_cast<size_t>(doc);
        if (duplicate) {
            removed++;
            roots.insert(groups[static_cast<size_t>(doc)]);
        }
        if (duplicate == dups) std::cout << lines[i] << '\n';
    }
    if (!quiet)
        std::cerr << "neardup: kept " << index.size() - removed << " of " << index.size() << " documents, removed "
                  << removed << " near-duplicates in " << roots.size() << (roots.size() == 1 ? " group\n" : " groups\n");
    return 0;
}
