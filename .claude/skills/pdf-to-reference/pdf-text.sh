#!/usr/bin/env bash
# Read a PDF on this machine, so that only text has to be read afterwards.
#
#   pdf-text.sh <file.pdf> <outdir> [first last]
#   pdf-text.sh --crop <file.pdf> <page> <x> <y> <w> <h> <out.png>
#
# The first form gives two independent readings of each page:
#   <outdir>/layer/pNNN.txt   the PDF's own text layer (empty for a plain scan)
#   <outdir>/ocr/pNNN.txt     tesseract's reading of the page at 300 dpi
#   <outdir>/diff/pNNN.txt    numbers that are in one reading only: "<" layer, ">" ocr
#   <outdir>/summary.tsv      one line for each page
# NNN is the PDF page number, not the printed one.
#
# The second form renders part of one page. x, y, w and h are percentages of the page.
#
# Needs poppler and tesseract.
set -euo pipefail

die() { echo "pdf-text: $*" >&2; exit 1; }
usage() {
    echo "usage: pdf-text.sh <file.pdf> <outdir> [first last]" >&2
    echo "       pdf-text.sh --crop <file.pdf> <page> <x> <y> <w> <h> <out.png>" >&2
    exit 2
}
is_num() { case "$1" in '' | *[!0-9]*) return 1 ;; esac; }

# Prints the page count.
open_pdf() {
    local tool pages
    for tool in pdfinfo pdftotext pdftoppm tesseract; do
        command -v "$tool" >/dev/null || die "$tool is not installed (brew install poppler tesseract)"
    done
    [ -f "$1" ] || die "no such file: $1"
    pages=$(pdfinfo "$1" 2>/dev/null | awk '/^Pages:/{print $2}') || true
    is_num "$pages" || die "not a PDF that poppler can read: $1"
    echo "$pages"
}

# The tokens a register map depends on: anything with a digit, and bare hex such as FF.
numbers() {
    tr -cs '[:alnum:]' '\n' <"$1" | LC_ALL=C grep -E '[0-9]|^[A-F]{2,4}$' | LC_ALL=C sort || true
}

one_page() {
    local pdf=$1 out=$2 n=$3 p tmp
    p=$(printf 'p%03d' "$n")
    tmp=$out/tmp/$p
    pdftotext -layout -f "$n" -l "$n" "$pdf" "$out/layer/$p.txt" 2>/dev/null ||
        die "page $n: pdftotext failed"
    pdftoppm -r 300 -gray -singlefile -f "$n" -l "$n" "$pdf" "$tmp" 2>/dev/null ||
        die "page $n: pdftoppm failed"
    OMP_THREAD_LIMIT=1 tesseract "$tmp.pgm" "$tmp" --psm 6 txt tsv >/dev/null 2>&1 ||
        die "page $n: tesseract failed"
    mv "$tmp.txt" "$out/ocr/$p.txt"

    numbers "$out/layer/$p.txt" >"$tmp.a"
    numbers "$out/ocr/$p.txt" >"$tmp.b"
    : >"$out/diff/$p.txt"
    local words low differ=-
    words=$(wc -w <"$out/layer/$p.txt" | tr -d ' ')
    if [ "$words" -gt 0 ]; then
        diff "$tmp.a" "$tmp.b" | grep '^[<>]' >"$out/diff/$p.txt" || true
        differ=$(wc -l <"$out/diff/$p.txt" | tr -d ' ')
    fi
    low=$(awk -F'\t' '$1==5 && $11<60 {n++} END {print n+0}' "$tmp.tsv")
    printf '%s\t%s\t%s\t%s\t%s\n' "$n" "$words" \
        "$(wc -w <"$out/ocr/$p.txt" | tr -d ' ')" "$low" "$differ" >"$tmp.row"
    rm -f "$tmp.pgm" "$tmp.tsv" "$tmp.a" "$tmp.b"
}

crop() {
    [ $# -eq 7 ] || usage
    local pdf=$1 page=$2 out=$7 v pages size
    for v in "$2" "$3" "$4" "$5" "$6"; do is_num "$v" || usage; done
    pages=$(open_pdf "$pdf")
    { [ "$page" -ge 1 ] && [ "$page" -le "$pages" ]; } || die "page $page is not in 1-$pages"
    { [ "$5" -gt 0 ] && [ "$6" -gt 0 ] && [ $(($3 + $5)) -le 100 ] && [ $(($4 + $6)) -le 100 ]; } ||
        die "the crop must be inside the page: x+w and y+h are 100 or less"
    # Points to pixels at 200 dpi. A rotated page has its width and height exchanged.
    size=$(pdfinfo -f "$page" -l "$page" "$pdf" 2>/dev/null | awk -v x="$3" -v y="$4" -v w="$5" -v h="$6" '
        /^Page +[0-9]+ size:/ {pw=$4; ph=$6}
        /^Page +[0-9]+ rot:/  {if ($4==90 || $4==270) {t=pw; pw=ph; ph=t}}
        END {s=200/72/100; printf "-x %d -y %d -W %d -H %d", x*pw*s, y*ph*s, w*pw*s, h*ph*s}')
    # shellcheck disable=SC2086  # $size is a list of options
    pdftoppm -r 200 -gray -png -cropbox -singlefile -f "$page" -l "$page" $size "$pdf" "${out%.png}" ||
        die "pdftoppm failed"
    echo "${out%.png}.png"
}

case "${1:-}" in
    --crop) shift; crop "$@"; exit ;;
    --page) shift; one_page "$@"; exit ;;
esac

{ [ $# -eq 2 ] || [ $# -eq 4 ]; } || usage
pdf=$1 out=$2
pages=$(open_pdf "$pdf")
first=${3:-1} last=${4:-$pages}
{ is_num "$first" && is_num "$last"; } || usage
{ [ "$first" -ge 1 ] && [ "$first" -le "$last" ] && [ "$last" -le "$pages" ]; } ||
    die "pages $first-$last are not in 1-$pages"

mkdir -p "$out/layer" "$out/ocr" "$out/diff" "$out/tmp"
rm -f "$out"/tmp/p*
seq "$first" "$last" | xargs -P 4 -I '{}' "$BASH" "$0" --page "$pdf" "$out" '{}' ||
    die "a page failed; $out is not complete"

{
    printf 'page\tlayer_words\tocr_words\tlow_confidence\tnumbers_differ\n'
    cat "$out"/tmp/p*.row | sort -n
} >"$out/summary.tsv"
rm -r "$out/tmp"

# A page with few words is a figure or blank. Many low-confidence words is a bad or sideways page.
awk -F'\t' '
    NR==1 {next}
    {n++; layer+=$2; ocr+=$3}
    $3<40 {few=few " " $1; next}
    $4*4>$3 {bad=bad " " $1}
    $5!="-" && $5>=10 {num=num " " $1}
    END {
        printf "%d pages: %d words in the text layer, %d by OCR\n", n, layer, ocr
        if (layer==0) print "no text layer: OCR is the only reading"
        if (few) print "few words (figure or blank):" few
        if (bad) print "poor OCR (over 1 word in 4 in doubt):" bad
        if (num) print "10 or more numbers differ:" num
    }' "$out/summary.tsv"
echo "text in $out"
