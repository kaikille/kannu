//! Runs the program on small specs and reads the pages it writes.

use std::fs;
use std::path::{Path, PathBuf};
use std::process::{Command, Output};

const START: &str = "\
# Design

What it is, see [the map](map.md) and [the rules](#the-rules). Read [the guide](../GUIDE.md#start).

## The rules

| Part | Rule |
|---|---|
| Size | Small, see [Places](map.md#places) |

- One `code` & <b>more</b>

### Small print

Text.

## The rules

Again.
";

const MAP: &str = "\
# The map

Part of [the design](design.md).

## Places

```mermaid
graph TD
```
";

struct Site {
    folder: PathBuf,
    output: Output,
}

impl Site {
    fn page(&self, address: &str) -> String {
        fs::read_to_string(self.folder.join("pages").join(address).join("index.html")).unwrap()
    }

    fn said(&self) -> String {
        String::from_utf8_lossy(&self.output.stderr).into_owned()
    }
}

fn site(test: &str, files: &[(&str, &str)]) -> Site {
    let folder = Path::new(env!("CARGO_TARGET_TMPDIR")).join(test);
    let _ = fs::remove_dir_all(&folder);
    fs::create_dir_all(folder.join("specs")).unwrap();
    for (name, text) in files {
        fs::write(folder.join("specs").join(name), text).unwrap();
    }
    let output = Command::new(env!("CARGO_BIN_EXE_spec-pages"))
        .args([folder.join("specs"), folder.join("pages")])
        .args(["--start", "design.md", "--name", "The specs"])
        .args(["--address", "https://example.org/specs"])
        .args(["--source", "https://example.org/main/docs"])
        .output()
        .unwrap();
    Site { folder, output }
}

fn both(test: &str) -> Site {
    let site = site(test, &[("design.md", START), ("map.md", MAP)]);
    assert!(site.output.status.success(), "{}", site.said());
    site
}

#[test]
fn every_heading_has_a_page_at_its_id_on_github() {
    let site = both("headings");
    assert!(site.page("").contains("<h1>Design</h1>"));
    assert!(site.page("map").contains("<h1>The map</h1>"));
    assert!(site.page("map/places").contains("<h1>Places</h1>"));
    assert!(site.page("design/the-rules").contains("<h1>The rules</h1>"));
    assert!(site.page("design/the-rules-1").contains("<p>Again.</p>"));
}

#[test]
fn a_level_shows_its_own_text_and_the_names_of_its_parts() {
    let site = both("parts");
    let rules = site.page("design/the-rules");
    assert!(rules.contains("href=\"../../design/small-print/\"><span>Small print</span>"));
    assert!(!rules.contains("<p>Text.</p>"));
    assert!(!site.page("").contains("Small print"));
}

#[test]
fn links_between_specs_lead_to_pages_and_other_links_to_the_source() {
    let site = both("links");
    let start = site.page("");
    assert!(start.contains("<a class=\"spec\" href=\"map/\">the map</a>"));
    assert!(start.contains("<a class=\"spec\" href=\"design/the-rules/\">the rules</a>"));
    assert!(start.contains("<a href=\"https://example.org/main/GUIDE.md#start\">the guide</a>"));
    assert!(
        site.page("map")
            .contains("<a class=\"spec\" href=\"../\">the design</a>")
    );
    assert!(
        site.page("design/the-rules")
            .contains("href=\"../../map/places/\">Places</a>")
    );
}

#[test]
fn a_page_names_the_levels_above_it() {
    let small_print = both("above").page("design/small-print");
    assert!(small_print.contains(
        "<li><a href=\"../../\">The specs</a></li>\
         <li><a href=\"../../design/the-rules/\">The rules</a></li>"
    ));
}

#[test]
fn a_cell_names_its_column_and_html_in_a_spec_stays_text() {
    let rules = both("table").page("design/the-rules");
    assert!(rules.contains("<span class=\"column\" aria-hidden=\"true\">Rule</span>Small, see"));
    assert!(rules.contains("<code>code</code> &amp; &lt;b&gt;more&lt;/b&gt;"));
}

#[test]
fn a_diagram_keeps_its_source_until_it_is_drawn() {
    let places = both("diagram").page("map/places");
    assert!(places.contains("aria-label=\"Diagram\"><pre>graph TD\n</pre></figure>"));
}

#[test]
fn a_file_no_spec_links_is_listed_at_the_start() {
    let site = site(
        "unlinked",
        &[("design.md", "# Design\n"), ("alone.md", "# Alone\n")],
    );
    assert!(site.page("").contains("href=\"alone/\"><span>Alone</span>"));
}

#[test]
fn a_dead_link_stops_it_before_it_writes() {
    let site = site(
        "dead",
        &[("design.md", "# Design\n\n[a](#none) [b](none.md)\n")],
    );
    assert!(!site.output.status.success());
    assert!(site.said().contains("design.md:3: no #none"));
    assert!(site.said().contains("design.md:3: no none.md"));
    assert!(!site.folder.join("pages").exists());
}
