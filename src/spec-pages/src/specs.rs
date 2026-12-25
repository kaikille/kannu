//! Reads the Markdown and splits it into levels: a file is one, and so is each heading in it.

use std::collections::HashMap;

use comrak::nodes::{Node, NodeValue};
use comrak::{Anchorizer, Arena, Options, parse_document};

/// The scheme that marks a link to another level once its address is known.
pub const LEVEL_LINK: &str = "level:";

pub struct Level<'a> {
    /// The folder of its page under the site's address, "" for the start.
    pub address: String,
    pub file: String,
    pub title: Option<Node<'a>>,
    pub title_text: String,
    pub blocks: Vec<Node<'a>>,
    pub parts: Vec<usize>,
    pub above: Option<usize>,
    rank: u8,
}

pub struct Specs<'a> {
    pub levels: Vec<Level<'a>>,
    /// The file whose page is the start, without its ending.
    pub start: String,
}

impl<'a> Specs<'a> {
    /// `source` is the address of the folder the Markdown is shown in, for links that leave it.
    pub fn read(
        arena: &'a Arena<'a>,
        texts: &[(String, String)],
        start: &str,
        source: &str,
    ) -> Result<Self, Vec<String>> {
        let mut levels = Vec::new();
        let mut ids = HashMap::new();
        for (file, text) in texts {
            let root = parse_document(arena, text, &markdown());
            split(root, file, file == start, &mut levels, &mut ids);
        }
        let Some(first) = levels.iter().position(|level| level.address.is_empty()) else {
            return Err(vec![format!("no {start} to start from")]);
        };
        for (index, level) in levels.iter_mut().enumerate() {
            if index != first && level.above.is_none() {
                level.above = Some(first);
            }
        }

        let mut problems = Vec::new();
        let mut linked = vec![Vec::new(); levels.len()];
        for (index, level) in levels.iter().enumerate() {
            for block in &level.blocks {
                for node in block.descendants() {
                    let mut data = node.data_mut();
                    let line = data.sourcepos.start.line;
                    if let NodeValue::Link(link) = &mut data.value {
                        match resolve(&link.url, &level.file, source, &ids) {
                            Ok(Target::Level(to)) => {
                                link.url = format!("{LEVEL_LINK}{}", levels[to].address);
                                linked[index].push(to);
                            }
                            Ok(Target::Elsewhere(url)) => link.url = url,
                            Err(()) => {
                                problems.push(format!("{}:{line}: no {}", level.file, link.url));
                            }
                        }
                    }
                }
            }
        }
        if !problems.is_empty() {
            return Err(problems);
        }
        let unlinked = files_without_a_link(&levels, &linked, first);
        levels[first].parts.extend(unlinked);
        Ok(Self {
            levels,
            start: stem(start).to_owned(),
        })
    }
}

pub fn markdown() -> Options<'static> {
    let mut options = Options::default();
    options.extension.table = true;
    options.extension.autolink = true;
    options.extension.strikethrough = true;
    options.extension.tasklist = true;
    options
}

/// The text of a node without its markup, on one line.
pub fn plain(node: Node<'_>) -> String {
    let mut text = String::new();
    for inner in node.descendants() {
        match &inner.data().value {
            NodeValue::Text(literal) => text.push_str(literal),
            NodeValue::Code(code) => text.push_str(&code.literal),
            NodeValue::SoftBreak | NodeValue::LineBreak => text.push(' '),
            _ => {}
        }
    }
    text
}

fn stem(file: &str) -> &str {
    file.strip_suffix(".md").unwrap_or(file)
}

fn split<'a>(
    root: Node<'a>,
    file: &str,
    is_start: bool,
    levels: &mut Vec<Level<'a>>,
    ids: &mut HashMap<(String, String), usize>,
) {
    let whole = levels.len();
    levels.push(Level {
        address: if is_start {
            String::new()
        } else {
            format!("{}/", stem(file))
        },
        file: file.to_owned(),
        title: None,
        title_text: stem(file).to_owned(),
        blocks: Vec::new(),
        parts: Vec::new(),
        above: None,
        rank: 0,
    });
    ids.insert((file.to_owned(), String::new()), whole);

    let mut anchors = Anchorizer::new();
    for block in root.children() {
        let NodeValue::Heading(heading) = &block.data().value else {
            let last = levels.len() - 1;
            levels[last].blocks.push(block);
            continue;
        };
        let title_text = plain(block);
        let id = anchors.anchorize(&title_text);
        let names_the_file = levels.len() == whole + 1
            && levels[whole].title.is_none()
            && levels[whole].blocks.is_empty();
        if names_the_file {
            levels[whole].title = Some(block);
            levels[whole].title_text = title_text;
            ids.insert((file.to_owned(), id), whole);
            continue;
        }
        let mut above = levels.len() - 1;
        while above != whole && levels[above].rank >= heading.level {
            above = levels[above].above.unwrap_or(whole);
        }
        let index = levels.len();
        levels[above].parts.push(index);
        levels.push(Level {
            address: format!("{}/{id}/", stem(file)),
            file: file.to_owned(),
            title: Some(block),
            title_text,
            blocks: Vec::new(),
            parts: Vec::new(),
            above: Some(above),
            rank: heading.level,
        });
        ids.insert((file.to_owned(), id), index);
    }
}

enum Target {
    Level(usize),
    Elsewhere(String),
}

fn resolve(
    url: &str,
    file: &str,
    source: &str,
    ids: &HashMap<(String, String), usize>,
) -> Result<Target, ()> {
    if url.contains("://") || url.starts_with("mailto:") {
        return Ok(Target::Elsewhere(url.to_owned()));
    }
    let (path, id) = url.split_once('#').unwrap_or((url, ""));
    let path = if path.is_empty() {
        file
    } else {
        path.trim_start_matches("./")
    };
    if let Some(level) = ids.get(&(path.to_owned(), id.to_owned())) {
        return Ok(Target::Level(*level));
    }
    if ids.contains_key(&(path.to_owned(), String::new())) || !path.contains('/') {
        return Err(());
    }
    let mut folder = source.trim_end_matches('/');
    let mut rest = path;
    while let Some(above) = rest.strip_prefix("../") {
        folder = folder.rsplit_once('/').ok_or(())?.0;
        rest = above;
    }
    let mark = if id.is_empty() { "" } else { "#" };
    Ok(Target::Elsewhere(format!("{folder}/{rest}{mark}{id}")))
}

/// The files that no click would lead to from the start.
fn files_without_a_link(levels: &[Level<'_>], linked: &[Vec<usize>], first: usize) -> Vec<usize> {
    let mut seen = vec![false; levels.len()];
    let mut next = vec![first];
    while let Some(index) = next.pop() {
        if !std::mem::replace(&mut seen[index], true) {
            next.extend(levels[index].parts.iter().chain(&linked[index]));
        }
    }
    (0..levels.len())
        .filter(|&index| levels[index].rank == 0 && !seen[index])
        .collect()
}
