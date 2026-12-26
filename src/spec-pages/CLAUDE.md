# The specs' pages

The program, in Rust, that makes web pages of `src/docs/`, where a click on a link opens the spec
behind it under the text. `src/specs.rs` splits the Markdown into levels, one for each file and
heading, and `src/page.rs` writes a page for each. `site/specs.js` opens one level inside another
and `site/specs.css` is their look. `images/draw.sh` draws the icons and the picture that a shared
link shows. `tests/` holds the program's tests, which cargo runs, and `clicks.html`, which clicks
through the pages in a browser, with `serve.mjs`, which serves both. `publish.sh` puts the pages on
GitHub Pages. The rules that every part shares are in [src/CLAUDE.md](../CLAUDE.md).

## Testing and publishing

The program's tests and lints, its verify command, run from the repository root:

```bash
cargo test --manifest-path src/spec-pages/Cargo.toml && \
  cargo clippy --manifest-path src/spec-pages/Cargo.toml --all-targets -- -D warnings
```

This makes the pages of the specs as they stand in the checkout and serves them at
http://127.0.0.1:4817/kannu/specs/. It stops at a link to a heading or a spec that is not there,
so it also checks the links after a change to a spec. A diagram shows as its text here, since only
`publish.sh` downloads Mermaid, which draws it:

```bash
pages=$(mktemp -d)/pages && \
  cargo run --manifest-path src/spec-pages/Cargo.toml -- src/docs "$pages" \
  --start design.md --name "Kannu's specs" \
  --address https://kaikille.github.io/kannu/specs/ \
  --source https://github.com/kaikille/kannu/blob/main/src/docs/ && \
  node src/spec-pages/tests/serve.mjs "$pages"
```

While that runs, http://127.0.0.1:4817/clicks.html opens every page at a phone's width and clicks
each link to another level, and with `?width=1440` at a laptop's. Run both after a change to
`site/`: each ends with "0 problems. Done." in about 10 seconds, in a tab that stays in front.

The pages are for https://kaikille.github.io/kannu/specs/, in `specs/` on the branch `gh-pages`
beside the guests' page, and each of the two publish scripts leaves the other's files as they are.
They are not published yet (2026-12-26). Like the guests' page, they change what others see, so a
session asks Akira before each publish. The script takes the specs and the program at `HEAD`, or
at the commit it is given, once that is on `main`:

```bash
src/spec-pages/publish.sh
```
