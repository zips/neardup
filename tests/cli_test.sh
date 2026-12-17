#!/bin/sh
# End-to-end checks of the neardup command. Run by: make test
set -u
dir=$(mktemp -d)
trap 'rm -rf "$dir"' EXIT
failed=0
tab=$(printf '\t')

expect() { # expect NAME WANT GOT
    if [ "$2" != "$3" ]; then
        printf 'FAIL %s\n  want: %s\n  got:  %s\n' "$1" "$2" "$3"
        failed=1
    fi
}

a="the quick brown fox jumps over the lazy dog while the cat sleeps on the warm mat by the door"
b="a completely unrelated sentence about compilers, linkers and the order of static initialisation"

printf '%s\n%s\n\n%s!\nTHE QUICK BROWN FOX jumps over the lazy dog, while the cat sleeps on the warm mat by the door\n' \
    "$a" "$b" "$a" > "$dir/plain.txt"

expect "keeps the first of each group and blank lines" "$a
$b

." "$(./neardup --quiet "$dir/plain.txt"; echo .)"
expect "summary" "neardup: kept 2 of 4 documents, removed 2 near-duplicates in 1 group" \
    "$(./neardup "$dir/plain.txt" 2>&1 >/dev/null)"
expect "--dups lists what was removed" "$a!
THE QUICK BROWN FOX jumps over the lazy dog, while the cat sleeps on the warm mat by the door" \
    "$(./neardup --quiet --dups "$dir/plain.txt")"
expect "--pairs uses line numbers" "1${tab}4${tab}1.000
1${tab}5${tab}1.000
4${tab}5${tab}1.000" "$(./neardup --quiet --pairs "$dir/plain.txt")"
expect "standard input" "$a
$b

." "$(./neardup --quiet < "$dir/plain.txt"; echo .)"

cat > "$dir/data.jsonl" <<JSON
{"id": 1, "text": "$a"}
{"id": 2, "text": "$b"}
{"id": 3, "meta": {"text": "ignored"}, "text": "${a}."}
JSON
expect "JSONL compares one field and writes whole records" '{"id": 1, "text": "'"$a"'"}
{"id": 2, "text": "'"$b"'"}' "$(./neardup --quiet --field text "$dir/data.jsonl")"

printf '{"text": "ok"}\nnot json\n' > "$dir/bad.jsonl"
expect "a bad JSON line is an error" "neardup: line 2 is not a JSON object with a string \"text\" field (use --keep-bad to pass such lines through)" \
    "$(./neardup --field text "$dir/bad.jsonl" 2>&1 >/dev/null)"
expect "--keep-bad passes it through" '{"text": "ok"}
not json' "$(./neardup --quiet --keep-bad --field text "$dir/bad.jsonl")"

expect "a lower threshold catches looser copies" "1${tab}2" \
    "$(printf 'one two three four five six\none two three four five seven\n' | ./neardup --quiet --pairs --shingle 1 --threshold 0.7 | cut -f1,2)"

code() { "$@" >/dev/null 2>&1; echo $?; }
expect "missing file" 1 "$(code ./neardup "$dir/missing.txt")"
expect "bad JSON" 1 "$(code ./neardup --field text "$dir/bad.jsonl")"
expect "bad threshold" 2 "$(code ./neardup --threshold 2 "$dir/plain.txt")"
expect "bad shingle" 2 "$(code ./neardup --shingle 2.5 "$dir/plain.txt")"
expect "unknown option" 2 "$(code ./neardup --fast "$dir/plain.txt")"
expect "two files" 2 "$(code ./neardup "$dir/plain.txt" "$dir/plain.txt")"
expect "--dups with --pairs" 2 "$(code ./neardup --dups --pairs "$dir/plain.txt")"
expect "--field without a name" 2 "$(code ./neardup --field)"
expect "help" 0 "$(code ./neardup --help)"
expect "version" "neardup 0.1.0" "$(./neardup --version)"

if [ "$failed" = 0 ]; then echo "command checks passed"; fi
exit "$failed"
