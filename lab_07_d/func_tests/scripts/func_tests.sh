#!/bin/bash
set -eu
cd "$(dirname "$0")/../.."
test_dir=$(mktemp -d)
trap 'rm -rf "$test_dir"' EXIT
cp app.exe "$test_dir/"
mkdir "$test_dir/bin"
cat > "$test_dir/bin/dot" <<'SH'
#!/bin/sh
set -eu
test "$#" -eq 1 && test "$1" = "-Tpng"
grep -q '^digraph tree {'
printf '\211PNG\r\n\032\n'
SH
chmod +x "$test_dir/bin/dot"
for input in func_tests/data/pos_*_in.txt; do
    rm -f "$test_dir/recovery.txt"
    cp func_tests/data/words.txt func_tests/data/empty.txt "$test_dir/"
    printf 'a y\n' > "$test_dir/more.txt"
    printf 'b %0128d\n' 0 > "$test_dir/invalid.txt"
    (cd "$test_dir" && PATH="$test_dir/bin:$PATH" ./app.exe) < "$input" > "$test_dir/output.txt"
    bash func_tests/scripts/comparator.sh "${input%_in.txt}_out.txt" "$test_dir/output.txt"
    case "$input" in
        */pos_02_in.txt)
            dot_file="$test_dir/words.txt.dot"
            printf '\211PNG\r\n\032\n' | cmp - "$test_dir/words.txt.png"
            test "$(grep -c ' -> ' "$dot_file")" -eq 2
            grep -Fq '[label="L"];' "$dot_file"
            grep -Fq '[label="R"];' "$dot_file"
            grep -Fq '[label="a (2)"];' "$dot_file"
            grep -Fq '[label="t (1)"];' "$dot_file"
            grep -Fq '[label="z (1)"];' "$dot_file"
            ;;
        */pos_03_in.txt)
            printf 'cat\n' | diff - "$test_dir/recovery.txt"
            printf 'cat\n' | diff - "$test_dir/empty.txt"
            ;;
        */pos_04_in.txt)
            printf 't\na\na\nz\n' | diff - "$test_dir/recovery.txt"
            cmp func_tests/data/words.txt "$test_dir/words.txt"
            ;;
        */pos_05_in.txt)
            printf 'm\nm\nm\na\na\na\nt\nz\ny\n' | diff - "$test_dir/result.txt"
            cmp "$test_dir/result.txt" "$test_dir/recovery.txt"
            printf '\211PNG\r\n\032\n' | cmp - "$test_dir/empty.txt.png"
            cmp func_tests/data/words.txt "$test_dir/words.txt"
            printf 'a y\n' | diff - "$test_dir/more.txt"
            ;;
    esac
    test -z "$(find "$test_dir" -name '*.tree.txt' -o -name 'tree.recovery.txt')"
    echo "$(basename "$input"): PASS"
done
