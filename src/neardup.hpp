// neardup: find near-duplicate documents with MinHash and locality-sensitive hashing.
//
// Candidates come from LSH over MinHash signatures; every candidate pair is then
// confirmed with the exact Jaccard similarity of the two shingle sets, so a pair
// is only reported when it really is at or above the threshold.
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace neardup {

inline constexpr const char* kVersion = "0.1.0";

struct Options {
    int shingle = 5;          // words per shingle
    int permutations = 128;   // MinHash signature length
    int bands = 32;           // LSH bands; permutations must divide evenly
    double threshold = 0.8;   // minimum Jaccard similarity to call two documents duplicates
};

// Lowercase ASCII letters, split on anything that is not a letter, digit or
// non-ASCII byte. Returns the words.
std::vector<std::string_view> words(std::string_view text, std::string& storage);

// Sorted, unique 64-bit hashes of the word n-grams. A text with fewer than n
// words becomes one shingle of all its words; an empty text has none.
std::vector<uint64_t> shingles(std::string_view text, int n);

// Exact Jaccard similarity of two sorted, unique sets. Two empty sets count as 1.
double jaccard(const std::vector<uint64_t>& a, const std::vector<uint64_t>& b);

struct Pair {
    size_t a;  // a < b
    size_t b;
    double similarity;
};

class Index {
public:
    explicit Index(Options options = {});
    // Add a document. Its id is its position: the first is 0.
    size_t add(std::string_view text);
    // All pairs at or above the threshold, sorted by a, then b.
    std::vector<Pair> pairs() const;
    // For each document, the id of the first document in its group of
    // duplicates (itself when it has none). Groups are joined transitively.
    std::vector<size_t> groups() const;
    size_t size() const { return sets_.size(); }

private:
    Options options_;
    std::vector<uint64_t> seeds_;
    std::vector<std::vector<uint64_t>> sets_;
    std::vector<std::vector<uint64_t>> signatures_;
};

// Read the string value of a top-level key from one line of JSON. Returns
// nothing when the line is not an object, the key is missing, or its value is
// not a string. Escapes, including \u surrogate pairs, are decoded to UTF-8.
std::optional<std::string> json_field(std::string_view line, std::string_view key);

}  // namespace neardup
