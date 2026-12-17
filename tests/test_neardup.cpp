// Unit tests for neardup. Build and run with: make test
#include <cmath>
#include <iostream>
#include <random>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>

#include "../src/neardup.hpp"

static int checks = 0, failures = 0;

#define CHECK(condition)                                                                 \
    do {                                                                                 \
        checks++;                                                                        \
        if (!(condition)) {                                                              \
            failures++;                                                                  \
            std::cout << "FAIL " << __FILE__ << ":" << __LINE__ << ": " #condition "\n"; \
        }                                                                                \
    } while (0)

using neardup::Index;
using neardup::Options;

static void test_words() {
    std::string storage;
    auto list = neardup::words("Hello, WORLD! it's  2026 -- caf\xC3\xA9", storage);
    std::vector<std::string> got(list.begin(), list.end());
    CHECK((got == std::vector<std::string>{"hello", "world", "it", "s", "2026", "caf\xC3\xA9"}));
    CHECK(neardup::words("  ...  ", storage).empty());
}

static void test_shingles() {
    CHECK(neardup::shingles("", 5).empty());
    CHECK(neardup::shingles("one two", 5).size() == 1);  // shorter than n: one shingle
    CHECK(neardup::shingles("a b c d e f", 3).size() == 4);
    CHECK(neardup::shingles("a b a b a b", 2).size() == 2);  // repeats count once
    // Punctuation, case and spacing do not matter; word boundaries do.
    CHECK(neardup::shingles("The quick, brown fox!", 2) == neardup::shingles("the   QUICK brown fox", 2));
    CHECK(neardup::shingles("ab c", 1) != neardup::shingles("a bc", 1));
    bool threw = false;
    try {
        neardup::shingles("x", 0);
    } catch (const std::invalid_argument&) {
        threw = true;
    }
    CHECK(threw);
}

static void test_jaccard() {
    CHECK(neardup::jaccard({}, {}) == 1.0);
    CHECK(neardup::jaccard({1, 2}, {}) == 0.0);
    CHECK(neardup::jaccard({1, 2, 3}, {2, 3, 4}) == 0.5);
    CHECK(neardup::jaccard({1, 2, 3}, {1, 2, 3}) == 1.0);
}

static const char* kBase =
    "Retrieval augmented generation combines a search step with a language model so that answers "
    "can cite documents the model never saw during training, which keeps them current and checkable. "
    "The retriever picks a handful of passages for each question, the passages are placed in the prompt, "
    "and the model is told to answer from them and to say so when they do not contain the answer.";

static void test_finds_near_duplicates_and_groups_them() {
    Index index;
    index.add(kBase);                                                       // 0
    index.add(std::string(kBase) + " Read more on our blog.");              // 1: a footer added
    index.add("A completely different note about baking sourdough bread at home with a starter.");  // 2
    std::string edited = kBase;
    edited.replace(edited.find("current"), 7, "fresh");
    index.add(edited);                                                      // 3: one word changed
    std::string shouted = kBase;
    for (char& c : shouted) c = static_cast<char>(c >= 'a' && c <= 'z' ? c - 32 : c);
    for (size_t at = shouted.find(", "); at != std::string::npos; at = shouted.find(", ", at + 4)) shouted.replace(at, 2, " -- ");
    index.add(shouted);                                                     // 4: case and punctuation only
    index.add("");                                                          // 5: empty

    auto pairs = index.pairs();
    std::set<std::pair<size_t, size_t>> found;
    for (const auto& p : pairs) {
        found.insert({p.a, p.b});
        CHECK(p.a < p.b && p.similarity >= 0.8 && p.similarity <= 1.0);
    }
    CHECK(found.count({0, 1}) && found.count({0, 3}) && found.count({0, 4}));
    CHECK(!found.count({0, 2}) && !found.count({0, 5}) && !found.count({2, 5}));
    for (const auto& p : pairs)
        if (p.a == 0 && p.b == 4) CHECK(p.similarity == 1.0);  // only case and punctuation differ

    auto groups = index.groups();
    CHECK((groups == std::vector<size_t>{0, 0, 2, 0, 0, 5}));
}

static void test_threshold_is_exact() {
    // Two documents with a known Jaccard similarity: 6 shared shingles of 1 word out of 10 in the union.
    Options options;
    options.shingle = 1;
    options.threshold = 0.6;
    Index at(options);
    at.add("a b c d e f g h");
    at.add("a b c d e f i j");
    auto pairs = at.pairs();
    CHECK(pairs.size() == 1 && std::fabs(pairs[0].similarity - 0.6) < 1e-12);

    options.threshold = 0.61;
    Index above(options);
    above.add("a b c d e f g h");
    above.add("a b c d e f i j");
    CHECK(above.pairs().empty());
}

// In a short text one changed word touches a large share of the shingles:
// 30 words and one edit give a similarity of about 0.79, so it is not a duplicate at 0.8.
static void test_a_short_text_with_one_change_falls_below() {
    const std::string text = "Retrieval augmented generation combines a search step with a language model so that answers "
                             "can cite documents the model never saw during training, which keeps them current and checkable.";
    std::string edited = text;
    edited.replace(edited.find("current"), 7, "fresh");
    Index strict;
    strict.add(text);
    strict.add(edited);
    CHECK(strict.pairs().empty());
    Options options;
    options.threshold = 0.75;
    Index loose(options);
    loose.add(text);
    loose.add(edited);
    CHECK(loose.pairs().size() == 1);
}

static void test_transitive_groups_keep_the_first() {
    Options options;
    options.shingle = 1;
    options.threshold = 0.7;
    Index index(options);
    index.add("w1 w2 w3 w4 w5 w6 w7 w8 w9 w10");      // 0
    index.add("w1 w2 w3 w4 w5 w6 w7 w8 w9 x10");      // 1: close to 0
    index.add("w1 w2 w3 w4 w5 w6 w7 w8 x9 x10");      // 2: close to 1, less close to 0
    index.add("y1 y2 y3 y4 y5 y6 y7 y8 y9 y10");      // 3
    auto groups = index.groups();
    CHECK(groups[0] == 0 && groups[1] == 0 && groups[2] == 0 && groups[3] == 3);
}

// With many random documents, every pair the index reports must be real, and
// it should find nearly all real ones: LSH may miss a pair, never invent one.
static void test_against_brute_force() {
    std::mt19937 rng(7);
    std::uniform_int_distribution<int> word(0, 400);
    std::vector<std::string> docs;
    for (int i = 0; i < 300; i++) {
        std::string doc;
        for (int w = 0; w < 60; w++) doc += "t" + std::to_string(word(rng)) + " ";
        docs.push_back(doc);
    }
    // Make 60 edited copies with a few words replaced.
    for (int i = 0; i < 60; i++) {
        std::string copy = docs[static_cast<size_t>(i * 3)];
        size_t pos = copy.find(' ', static_cast<size_t>(word(rng)) % (copy.size() - 1));
        copy.insert(pos == std::string::npos ? copy.size() : pos, " extra" + std::to_string(i));
        docs.push_back(copy);
    }
    Index index;
    std::vector<std::vector<uint64_t>> sets;
    for (const auto& d : docs) {
        index.add(d);
        sets.push_back(neardup::shingles(d, 5));
    }
    std::set<std::pair<size_t, size_t>> truth;
    for (size_t a = 0; a < docs.size(); a++)
        for (size_t b = a + 1; b < docs.size(); b++)
            if (neardup::jaccard(sets[a], sets[b]) >= 0.8) truth.insert({a, b});
    auto pairs = index.pairs();
    size_t real = 0;
    for (const auto& p : pairs) real += truth.count({p.a, p.b});
    CHECK(real == pairs.size());                 // no false positives, ever
    CHECK(truth.size() >= 60);
    CHECK(pairs.size() * 100 >= truth.size() * 98);  // recall of at least 98% at this threshold
}

static void test_options_are_checked() {
    auto rejects = [](Options o) {
        try {
            Index index(o);
        } catch (const std::invalid_argument&) {
            return true;
        }
        return false;
    };
    Options o;
    o.bands = 7;  // 128 is not a multiple of 7
    CHECK(rejects(o));
    o = Options{};
    o.threshold = 0;
    CHECK(rejects(o));
    o.threshold = 1.5;
    CHECK(rejects(o));
    o = Options{};
    o.shingle = 0;
    CHECK(rejects(o));
    CHECK(!rejects(Options{}));
}

static void test_json_field() {
    using neardup::json_field;
    CHECK(json_field(R"({"text": "hello"})", "text") == std::string("hello"));
    CHECK(json_field(R"({"id": 3, "meta": {"text": "nested"}, "tags": ["a", {"b": null}], "text": "top"})", "text") ==
          std::string("top"));
    CHECK(json_field(R"(  {"text":"a\"b\\c\/d\n\tz"}  )", "text") == std::string("a\"b\\c/d\n\tz"));
    CHECK(json_field(R"({"text": "caf\u00e9 \ud83d\ude80"})", "text") == std::string("caf\xC3\xA9 \xF0\x9F\x9A\x80"));
    CHECK(json_field(R"({"text": "lone \ud800 surrogate"})", "text") == std::string("lone \xEF\xBF\xBD surrogate"));
    CHECK(json_field(R"({"text": 42})", "text") == std::nullopt);         // not a string
    CHECK(json_field(R"({"body": "x"})", "text") == std::nullopt);        // missing
    CHECK(json_field(R"({})", "text") == std::nullopt);
    CHECK(json_field(R"(["text", "x"])", "text") == std::nullopt);        // not an object
    CHECK(json_field(R"({"text": "x"} trailing)", "text") == std::nullopt);
    CHECK(json_field(R"({"text": "unterminated})", "text") == std::nullopt);
    CHECK(json_field(R"({"a": tru, "text": "x"})", "text") == std::nullopt);
    CHECK(json_field(R"({"text": "first", "text": "second"})", "text") == std::string("first"));
    CHECK(json_field(R"({"n": -1.5e3, "ok": true, "no": false, "z": null, "text": "x"})", "text") == std::string("x"));
    CHECK(json_field(std::string("{\"text\": \"tab\there\"}"), "text") == std::nullopt);  // raw control character
}

int main() {
    test_words();
    test_shingles();
    test_jaccard();
    test_finds_near_duplicates_and_groups_them();
    test_threshold_is_exact();
    test_a_short_text_with_one_change_falls_below();
    test_transitive_groups_keep_the_first();
    test_against_brute_force();
    test_options_are_checked();
    test_json_field();
    std::cout << checks << " checks, " << failures << " failed\n";
    return failures ? 1 : 0;
}
