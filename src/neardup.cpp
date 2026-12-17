#include "neardup.hpp"

#include <algorithm>
#include <limits>
#include <numeric>
#include <stdexcept>
#include <unordered_map>

namespace neardup {
namespace {

// SplitMix64: a fast, well-mixed 64-bit hash step.
uint64_t mix(uint64_t x) {
    x += 0x9E3779B97F4A7C15ULL;
    x = (x ^ (x >> 30)) * 0xBF58476D1CE4E5B9ULL;
    x = (x ^ (x >> 27)) * 0x94D049BB133111EBULL;
    return x ^ (x >> 31);
}

// FNV-1a over bytes, finished with mix so short strings spread well.
uint64_t hash_bytes(std::string_view s, uint64_t h = 0xCBF29CE484222325ULL) {
    for (unsigned char c : s) {
        h ^= c;
        h *= 0x100000001B3ULL;
    }
    return mix(h);
}

bool is_word_byte(unsigned char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c >= 0x80;
}

struct UnionFind {
    std::vector<size_t> parent;
    explicit UnionFind(size_t n) : parent(n) { std::iota(parent.begin(), parent.end(), size_t{0}); }
    size_t find(size_t x) {
        while (parent[x] != x) {
            parent[x] = parent[parent[x]];
            x = parent[x];
        }
        return x;
    }
    void join(size_t a, size_t b) {
        a = find(a);
        b = find(b);
        if (a == b) return;
        if (a > b) std::swap(a, b);
        parent[b] = a;  // the lower id is always the root, so it is the one kept
    }
};

}  // namespace

std::vector<std::string_view> words(std::string_view text, std::string& storage) {
    storage.assign(text.begin(), text.end());
    for (char& c : storage) {
        unsigned char u = static_cast<unsigned char>(c);
        if (u >= 'A' && u <= 'Z') c = static_cast<char>(u - 'A' + 'a');
    }
    std::vector<std::string_view> out;
    std::string_view all(storage);
    size_t i = 0;
    while (i < all.size()) {
        while (i < all.size() && !is_word_byte(static_cast<unsigned char>(all[i]))) i++;
        size_t start = i;
        while (i < all.size() && is_word_byte(static_cast<unsigned char>(all[i]))) i++;
        if (i > start) out.push_back(all.substr(start, i - start));
    }
    return out;
}

std::vector<uint64_t> shingles(std::string_view text, int n) {
    if (n < 1) throw std::invalid_argument("shingle size must be at least 1");
    std::string storage;
    auto list = words(text, storage);
    std::vector<uint64_t> out;
    if (list.empty()) return out;
    size_t size = static_cast<size_t>(n);
    size_t count = list.size() >= size ? list.size() - size + 1 : 1;
    size_t width = std::min(size, list.size());
    out.reserve(count);
    for (size_t i = 0; i < count; i++) {
        uint64_t h = 0xCBF29CE484222325ULL;
        for (size_t j = 0; j < width; j++) {
            h = hash_bytes(list[i + j], h);
            h = mix(h ^ 0x20);  // a word boundary, so "ab c" and "a bc" differ
        }
        out.push_back(h);
    }
    std::sort(out.begin(), out.end());
    out.erase(std::unique(out.begin(), out.end()), out.end());
    return out;
}

double jaccard(const std::vector<uint64_t>& a, const std::vector<uint64_t>& b) {
    if (a.empty() && b.empty()) return 1.0;
    size_t i = 0, j = 0, shared = 0;
    while (i < a.size() && j < b.size()) {
        if (a[i] == b[j]) {
            shared++;
            i++;
            j++;
        } else if (a[i] < b[j]) {
            i++;
        } else {
            j++;
        }
    }
    return static_cast<double>(shared) / static_cast<double>(a.size() + b.size() - shared);
}

Index::Index(Options options) : options_(options) {
    if (options_.shingle < 1) throw std::invalid_argument("shingle size must be at least 1");
    if (options_.permutations < 1 || options_.bands < 1 || options_.permutations % options_.bands != 0)
        throw std::invalid_argument("permutations must be a positive multiple of bands");
    if (!(options_.threshold > 0.0 && options_.threshold <= 1.0))
        throw std::invalid_argument("threshold must be above 0 and at most 1");
    seeds_.resize(static_cast<size_t>(options_.permutations));
    for (size_t i = 0; i < seeds_.size(); i++) seeds_[i] = mix(0x5EED0000ULL + i);
}

size_t Index::add(std::string_view text) {
    sets_.push_back(shingles(text, options_.shingle));
    const auto& set = sets_.back();
    std::vector<uint64_t> signature(seeds_.size(), std::numeric_limits<uint64_t>::max());
    for (uint64_t value : set)
        for (size_t i = 0; i < seeds_.size(); i++) signature[i] = std::min(signature[i], mix(value ^ seeds_[i]));
    signatures_.push_back(std::move(signature));
    return sets_.size() - 1;
}

std::vector<Pair> Index::pairs() const {
    const size_t rows = static_cast<size_t>(options_.permutations / options_.bands);
    std::vector<std::pair<size_t, size_t>> candidates;
    std::unordered_map<uint64_t, std::vector<size_t>> buckets;
    for (size_t band = 0; band < static_cast<size_t>(options_.bands); band++) {
        buckets.clear();
        for (size_t doc = 0; doc < signatures_.size(); doc++) {
            uint64_t h = mix(band + 1);
            for (size_t r = 0; r < rows; r++) h = mix(h ^ signatures_[doc][band * rows + r]);
            buckets[h].push_back(doc);
        }
        for (const auto& [key, docs] : buckets) {
            (void)key;
            for (size_t i = 0; i < docs.size(); i++)
                for (size_t j = i + 1; j < docs.size(); j++) candidates.emplace_back(docs[i], docs[j]);
        }
    }
    std::sort(candidates.begin(), candidates.end());
    candidates.erase(std::unique(candidates.begin(), candidates.end()), candidates.end());
    std::vector<Pair> out;
    for (auto [a, b] : candidates) {
        double similarity = jaccard(sets_[a], sets_[b]);
        if (similarity >= options_.threshold) out.push_back({a, b, similarity});
    }
    return out;
}

std::vector<size_t> Index::groups() const {
    UnionFind uf(sets_.size());
    for (const auto& pair : pairs()) uf.join(pair.a, pair.b);
    std::vector<size_t> out(sets_.size());
    for (size_t i = 0; i < out.size(); i++) out[i] = uf.find(i);
    return out;
}

namespace {

class JsonReader {
public:
    explicit JsonReader(std::string_view s) : s_(s) {}

    void space() {
        while (i_ < s_.size() && (s_[i_] == ' ' || s_[i_] == '\t' || s_[i_] == '\r' || s_[i_] == '\n')) i_++;
    }
    bool take(char c) {
        space();
        if (i_ < s_.size() && s_[i_] == c) {
            i_++;
            return true;
        }
        return false;
    }
    bool at_end() {
        space();
        return i_ == s_.size();
    }
    char peek() {
        space();
        return i_ < s_.size() ? s_[i_] : '\0';
    }

    static void utf8(std::string& out, uint32_t cp) {
        if (cp < 0x80) {
            out += static_cast<char>(cp);
        } else if (cp < 0x800) {
            out += static_cast<char>(0xC0 | (cp >> 6));
            out += static_cast<char>(0x80 | (cp & 0x3F));
        } else if (cp < 0x10000) {
            out += static_cast<char>(0xE0 | (cp >> 12));
            out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
            out += static_cast<char>(0x80 | (cp & 0x3F));
        } else {
            out += static_cast<char>(0xF0 | (cp >> 18));
            out += static_cast<char>(0x80 | ((cp >> 12) & 0x3F));
            out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
            out += static_cast<char>(0x80 | (cp & 0x3F));
        }
    }

    bool hex4(uint32_t& value) {
        if (i_ + 4 > s_.size()) return false;
        value = 0;
        for (int k = 0; k < 4; k++) {
            char c = s_[i_++];
            value <<= 4;
            if (c >= '0' && c <= '9') value |= static_cast<uint32_t>(c - '0');
            else if (c >= 'a' && c <= 'f') value |= static_cast<uint32_t>(c - 'a' + 10);
            else if (c >= 'A' && c <= 'F') value |= static_cast<uint32_t>(c - 'A' + 10);
            else return false;
        }
        return true;
    }

    // Read a string; the opening quote must be next.
    bool string(std::string* out) {
        if (!take('"')) return false;
        while (i_ < s_.size()) {
            char c = s_[i_++];
            if (c == '"') return true;
            if (static_cast<unsigned char>(c) < 0x20) return false;
            if (c != '\\') {
                if (out) *out += c;
                continue;
            }
            if (i_ >= s_.size()) return false;
            char e = s_[i_++];
            switch (e) {
                case '"': case '\\': case '/': if (out) *out += e; break;
                case 'b': if (out) *out += '\b'; break;
                case 'f': if (out) *out += '\f'; break;
                case 'n': if (out) *out += '\n'; break;
                case 'r': if (out) *out += '\r'; break;
                case 't': if (out) *out += '\t'; break;
                case 'u': {
                    uint32_t cp;
                    if (!hex4(cp)) return false;
                    if (cp >= 0xD800 && cp <= 0xDBFF && i_ + 1 < s_.size() && s_[i_] == '\\' && s_[i_ + 1] == 'u') {
                        size_t back = i_;
                        i_ += 2;
                        uint32_t low;
                        if (hex4(low) && low >= 0xDC00 && low <= 0xDFFF) cp = 0x10000 + ((cp - 0xD800) << 10) + (low - 0xDC00);
                        else i_ = back;
                    }
                    if (cp >= 0xD800 && cp <= 0xDFFF) cp = 0xFFFD;  // a lone surrogate
                    if (out) utf8(*out, cp);
                    break;
                }
                default: return false;
            }
        }
        return false;
    }

    // Skip any value, checking that it is well formed.
    bool value(int depth = 0) {
        if (depth > 256) return false;
        char c = peek();
        if (c == '"') return string(nullptr);
        if (c == '{' || c == '[') {
            char close = c == '{' ? '}' : ']';
            i_++;
            if (take(close)) return true;
            do {
                if (c == '{' && (!string(nullptr) || !take(':'))) return false;
                if (!value(depth + 1)) return false;
            } while (take(','));
            return take(close);
        }
        size_t start = i_;
        while (i_ < s_.size() && std::string_view("+-.0123456789eEtruefalsn").find(s_[i_]) != std::string_view::npos) i_++;
        std::string_view word = s_.substr(start, i_ - start);
        if (word == "true" || word == "false" || word == "null") return true;
        return !word.empty() && (word[0] == '-' || (word[0] >= '0' && word[0] <= '9'));
    }

private:
    std::string_view s_;
    size_t i_ = 0;
};

}  // namespace

std::optional<std::string> json_field(std::string_view line, std::string_view key) {
    JsonReader reader(line);
    if (!reader.take('{')) return std::nullopt;
    std::optional<std::string> found;
    if (reader.take('}')) return reader.at_end() ? found : std::nullopt;
    do {
        std::string name;
        if (!reader.string(&name) || !reader.take(':')) return std::nullopt;
        if (name == key && !found && reader.peek() == '"') {
            std::string text;
            if (!reader.string(&text)) return std::nullopt;
            found = std::move(text);
        } else if (!reader.value()) {
            return std::nullopt;
        }
    } while (reader.take(','));
    if (!reader.take('}') || !reader.at_end()) return std::nullopt;
    return found;
}

}  // namespace neardup
