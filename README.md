# neardup

[![CI](https://github.com/zips/neardup/actions/workflows/ci.yml/badge.svg)](https://github.com/zips/neardup/actions/workflows/ci.yml)

Find and remove near-duplicate documents in LLM training data, fine-tuning sets and RAG corpora.

Scraped and generated text is full of copies that differ by a footer, a changed word or different punctuation. They waste training compute, skew evaluations and fill retrieval results with the same passage five times. neardup finds them with MinHash and locality-sensitive hashing, the method used to deduplicate large web datasets, then checks every candidate pair with the exact Jaccard similarity, so it never removes something that is not really a duplicate. One C++17 binary, no dependencies.

```console
$ neardup --field text corpus.jsonl > clean.jsonl
neardup: kept 20000 of 22000 documents, removed 2000 near-duplicates in 2000 groups
```

That run, 22,000 documents and 20 MB, takes under a second on one core.

## Install

```bash
git clone https://github.com/zips/neardup && cd neardup
make            # builds ./neardup
make test
```

## Use

Each line of the input is one document. The first document of each group of near-duplicates is kept, so the output stays in the original order.

```bash
neardup notes.txt > unique.txt                         # plain text, one document per line
neardup --field text data.jsonl > clean.jsonl          # JSONL: compare the "text" field, keep whole records
neardup --field text --dups data.jsonl > removed.jsonl # see what would be removed
neardup --field text --pairs data.jsonl                # every duplicate pair: line, line, similarity
cat data.jsonl | neardup --field text --threshold 0.7  # also remove looser copies
```

| Option | Meaning |
| --- | --- |
| `--field NAME` | Lines are JSON objects; compare the string in this top-level field |
| `--threshold T` | Minimum Jaccard similarity of the shingle sets, above 0 and up to 1. Default 0.8 |
| `--shingle N` | Words per shingle. Default 5. Smaller values match looser rewrites |
| `--dups` | Write the removed lines instead of the kept ones |
| `--pairs` | Write `line<TAB>line<TAB>similarity` for each duplicate pair |
| `--keep-bad` | Pass JSON lines that cannot be read through untouched, instead of stopping |
| `--quiet` | No summary on standard error |

Blank lines pass through and are never compared. Line numbers in `--pairs` start at 1.

## How it decides

1. **Normalise.** Text is lowercased and split into words on anything that is not a letter or digit, so case, punctuation and spacing do not matter. Non-ASCII letters are kept.
2. **Shingle.** Each document becomes the set of its 5-word sequences.
3. **Sign.** A 128-number MinHash signature summarises each set.
4. **Find candidates.** Signatures are split into 32 bands; documents that share any band become candidate pairs.
5. **Confirm.** Each candidate pair is scored with the exact Jaccard similarity of the two sets. Only pairs at or above the threshold count.
6. **Group.** Pairs are joined into groups (if A matches B and B matches C, all three are one group) and the earliest document of each group is kept.

The banding catches pairs at 0.8 similarity with near certainty. The tests compare it with a brute-force check of every pair: it reports no false pairs, and finds at least 98% of the true ones.

## Use it as a library

```cpp
#include "neardup.hpp"

neardup::Options options;                // shingle 5, threshold 0.8 by default
options.threshold = 0.9;
neardup::Index index(options);
for (const auto& doc : docs) index.add(doc);
for (auto [a, b, similarity] : index.pairs()) { /* ... */ }
std::vector<size_t> group = index.groups();   // group[i] == i means document i is kept
```

Compile `src/neardup.cpp` with your project.

## Good to know

- How much one edit matters depends on length. In a 30-word text, changing one word touches 5 of its 25 shingles and gives a similarity of about 0.79, just under the default. In a 300-word text the same edit gives about 0.97.
- Very short texts (fewer words than the shingle size) are treated as one shingle, so they only match when their words are identical.
- JSON lines must be objects with a string value at the chosen key. Escapes, including emoji written as `\u` surrogate pairs, are decoded before comparing.

## Limits

- It matches wording, not meaning. A paraphrase with different words is not a duplicate here; that needs embeddings.
- Everything is held in memory: the shingle sets and a 1 KB signature per document. A few million average-length documents fit in a few gigabytes; beyond that, shard the input.
- One thread.
- Documents that are each other's near-duplicates through a chain can end up in one group even when the two ends are less similar than the threshold. That is usually what you want for deduplication; use `--pairs` to see the direct matches.

MIT licensed.
