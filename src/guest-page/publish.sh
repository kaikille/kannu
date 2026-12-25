#!/usr/bin/env bash
# Publishes the guests' page: the page's files at a commit already pushed to main go to the
# root of the gh-pages branch, which GitHub Pages serves at https://kaikille.github.io/kannu/.
# The tests and this script stay out, and specs/ there, which src/spec-pages/publish.sh writes,
# stays as it is. Usage: src/guest-page/publish.sh [commit], HEAD by default.
set -euo pipefail

cd "$(git rev-parse --show-toplevel)"
git fetch -q origin main
git fetch -q origin gh-pages 2>/dev/null || true

source=$(git rev-parse --verify "${1:-HEAD}^{commit}")
if ! git merge-base --is-ancestor "$source" origin/main; then
  echo "publish: $source is not on origin/main; push it first" >&2
  exit 1
fi

files=$(git ls-tree "$source" src/guest-page/ |
  awk -F'\t' '$1 ~ / blob / && $2 ~ /\/[a-z-]+\.(html|js|css)$/ {
    sub(/.*\//, "", $2); print $1 "\t" $2 }')
if ! grep -q $'\tindex.html$' <<<"$files"; then
  echo "publish: no src/guest-page/index.html at $source" >&2
  exit 1
fi
empty=$(git hash-object -w --stdin </dev/null)
files+=$'\n'"100644 blob $empty"$'\t.nojekyll'

parent=()
if previous=$(git rev-parse -q --verify refs/remotes/origin/gh-pages); then
  files+=$'\n'$(git ls-tree "$previous" specs)
fi
tree=$(sed '/^$/d' <<<"$files" | git mktree)
if [ -n "$previous" ]; then
  if [ "$(git rev-parse "$previous^{tree}")" = "$tree" ]; then
    echo "publish: gh-pages already holds the page as of $(git rev-parse --short "$source")"
    exit 0
  fi
  parent=(-p "$previous")
fi
sign=()
[ "$(git config --bool commit.gpgSign || true)" = true ] && sign=(-S)

commit=$(git commit-tree "${sign[@]}" "${parent[@]}" "$tree" \
  -m "Publish the guests' page from main at $(git rev-parse --short "$source")" \
  -m "The page's files as commit $source on main has them.")
git push -q origin "$commit:refs/heads/gh-pages"
git fetch -q origin gh-pages
echo "publish: gh-pages is $(git rev-parse --short "$commit"), from main at $(git rev-parse --short "$source")"
