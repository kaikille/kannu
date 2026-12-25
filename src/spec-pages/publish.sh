#!/usr/bin/env bash
# Publishes the specs as pages: src/docs at a commit already pushed to main goes to specs/ on the
# gh-pages branch, which GitHub Pages serves at https://kaikille.github.io/kannu/specs/. The rest
# of the branch, which src/guest-page/publish.sh writes, stays as it is.
# Usage: src/spec-pages/publish.sh [commit], HEAD by default.
set -euo pipefail

mermaid=https://registry.npmjs.org/mermaid/-/mermaid-13.0.0.tgz
mermaid_sha256=b53f1c4cf2da9c6c17fc1f09c47e5468a53df95b946bf971de53fcd675e0400f

cd "$(git rev-parse --show-toplevel)"
git fetch -q origin main
git fetch -q origin gh-pages

source=$(git rev-parse --verify "${1:-HEAD}^{commit}")
if ! git merge-base --is-ancestor "$source" origin/main; then
  echo "publish: $source is not on origin/main; push it first" >&2
  exit 1
fi
previous=$(git rev-parse --verify refs/remotes/origin/gh-pages)
rest=$(git ls-tree "$previous" | awk -F'\t' '$2 != "specs"')
if ! grep -q $'\tindex.html$' <<<"$rest"; then
  echo "publish: no guests' page on gh-pages; publish it first" >&2
  exit 1
fi

work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
git archive "$source" src/docs src/spec-pages | tar -x -C "$work"
curl -fsSL -o "$work/mermaid.tgz" "$mermaid"
sha256sum --quiet -c <<<"$mermaid_sha256  $work/mermaid.tgz"
tar -xzf "$work/mermaid.tgz" -C "$work" package/dist/mermaid.min.js package/LICENSE

export CARGO_TARGET_DIR=${CARGO_TARGET_DIR:-$PWD/src/spec-pages/target}
cargo run -q --locked --manifest-path "$work/src/spec-pages/Cargo.toml" -- \
  "$work/src/docs" "$work/pages" --start design.md --name "Kannu's specs" \
  --address https://kaikille.github.io/kannu/specs/ \
  --source https://github.com/kaikille/kannu/blob/main/src/docs/ \
  --diagrams "$work/package/dist/mermaid.min.js"
cp "$work/package/LICENSE" "$work/pages/mermaid-license.txt"

git_dir=$(git rev-parse --absolute-git-dir)
specs=$(
  export GIT_DIR=$git_dir GIT_WORK_TREE=$work/pages GIT_INDEX_FILE=$work/index
  cd "$work/pages" && git add -A -f . && git write-tree
)
tree=$(printf '%s\n040000 tree %s\tspecs\n' "$rest" "$specs" | git mktree)
if [ "$(git rev-parse "$previous^{tree}")" = "$tree" ]; then
  echo "publish: gh-pages already holds the specs as of $(git rev-parse --short "$source")"
  exit 0
fi
sign=()
[ "$(git config --bool commit.gpgSign || true)" = true ] && sign=(-S)

commit=$(git commit-tree "${sign[@]}" -p "$previous" "$tree" \
  -m "Publish the specs from main at $(git rev-parse --short "$source")" \
  -m "The pages src/spec-pages makes of src/docs as commit $source on main has them.")
git push -q origin "$commit:refs/heads/gh-pages"
git fetch -q origin gh-pages
echo "publish: gh-pages is $(git rev-parse --short "$commit"), from main at $(git rev-parse --short "$source")"
