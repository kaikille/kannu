//! Writes a level as a page that reads well without a script. `site/specs.js` takes the text out
//! of these same pages to show a level inside another.

use std::fmt::{self, Write};

use comrak::html::{
    ChildRendering, Context, escape, format_document_with_formatter, format_node_default,
};
use comrak::nodes::{Node, NodeValue};
use comrak::options::Plugins;

use crate::specs::{LEVEL_LINK, Level, Specs, markdown, plain};

pub const ASSETS: [(&str, &[u8]); 5] = [
    ("specs.css", include_bytes!("../site/specs.css")),
    ("specs.js", include_bytes!("../site/specs.js")),
    ("icon.png", include_bytes!("../site/icon.png")),
    ("touch-icon.png", include_bytes!("../site/touch-icon.png")),
    ("share.png", include_bytes!("../site/share.png")),
];

const DESCRIPTION_LENGTH: usize = 200;

pub struct Site {
    pub name: String,
    /// Where the pages will be served, for the picture of a shared link.
    pub address: String,
    /// Where the Markdown is shown.
    pub source: String,
}

/// Every file to write, by its path under the site's address.
pub fn pages(specs: &Specs<'_>, site: &Site) -> Vec<(String, String)> {
    let mut pages: Vec<_> = specs
        .levels
        .iter()
        .map(|level| {
            (
                format!("{}index.html", level.address),
                page(level, specs, site),
            )
        })
        .collect();
    pages.push((format!("{}/index.html", specs.start), moved_up()));
    pages
}

fn page(level: &Level<'_>, specs: &Specs<'_>, site: &Site) -> String {
    let top = to_top(&level.address);
    let title = if level.address.is_empty() {
        escaped(&site.name)
    } else {
        format!("{} | {}", escaped(&level.title_text), escaped(&site.name))
    };
    let mut html = format!(
        r#"<!doctype html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<meta http-equiv="Content-Security-Policy" content="default-src 'none'; script-src 'self'; style-src 'self' 'unsafe-inline'; img-src 'self'; connect-src 'self'; base-uri 'none'; form-action 'none'">
<title>{title}</title>
<meta name="description" content="{description}">
<meta property="og:title" content="{title}">
<meta property="og:description" content="{description}">
<meta property="og:image" content="{address}share.png">
<meta property="og:image:width" content="1200">
<meta property="og:image:height" content="630">
<meta name="twitter:card" content="summary_large_image">
<link rel="icon" type="image/png" sizes="96x96" href="{top}icon.png">
<link rel="apple-touch-icon" href="{top}touch-icon.png">
<link rel="stylesheet" href="{top}specs.css">
<script src="{top}specs.js"></script>
</head>
<body>
<main data-site="{site}" data-title="{title}">
"#,
        site = escaped(&site.name),
        description = escaped(&description(level)),
        address = escaped(&site.address),
    );
    html.push_str(&way_up(level, specs, site));
    let _ = writeln!(html, "<h1>{}</h1>", title_html(level));
    html.push_str("<div class=\"text\">\n");
    for block in &level.blocks {
        push_block(&mut html, block, &top);
    }
    for &part in &level.parts {
        let part = &specs.levels[part];
        let _ = writeln!(
            html,
            "<div class=\"level\"><h2 class=\"bar\"><a class=\"spec\" href=\"{top}{}\"><span>{}</span></a></h2></div>",
            part.address,
            title_html(part),
        );
    }
    let _ = write!(
        html,
        "</div>\n<footer><a href=\"{}{}\">{} on GitHub</a></footer>\n</main>\n</body>\n</html>\n",
        escaped(&site.source),
        level.file,
        level.file,
    );
    html
}

/// The levels above this one, the start first.
fn way_up(level: &Level<'_>, specs: &Specs<'_>, site: &Site) -> String {
    let top = to_top(&level.address);
    let mut links = Vec::new();
    let mut above = level.above;
    while let Some(index) = above {
        let level = &specs.levels[index];
        let (address, name) = if level.address.is_empty() {
            (
                if top.is_empty() { "./" } else { &top }.to_owned(),
                escaped(&site.name),
            )
        } else {
            (format!("{top}{}", level.address), title_html(level))
        };
        links.push(format!("<li><a href=\"{address}\">{name}</a></li>"));
        above = level.above;
    }
    if links.is_empty() {
        return format!("<p class=\"way\">{}</p>\n", escaped(&site.name));
    }
    links.reverse();
    format!(
        "<nav class=\"way\" aria-label=\"Levels above\"><ol>{}</ol></nav>\n",
        links.concat()
    )
}

/// A page at the start file's own folder, for whoever shortens the address of a level under it.
fn moved_up() -> String {
    "<!doctype html>\n<html lang=\"en\">\n<meta charset=\"utf-8\">\n<title>Specs</title>\n\
     <meta http-equiv=\"refresh\" content=\"0; url=../\">\n<a href=\"../\">The specs</a>\n</html>\n"
        .to_owned()
}

fn to_top(address: &str) -> String {
    "../".repeat(address.matches('/').count())
}

fn escaped(text: &str) -> String {
    let mut html = String::new();
    let _ = escape(&mut html, text);
    html
}

fn title_html(level: &Level<'_>) -> String {
    let Some(title) = level.title else {
        return escaped(&level.title_text);
    };
    let mut html = String::new();
    for inline in title.children() {
        push_block(&mut html, inline, "");
    }
    html
}

fn description(level: &Level<'_>) -> String {
    let first = level
        .blocks
        .iter()
        .find(|block| matches!(block.data().value, NodeValue::Paragraph));
    let text = first.map_or_else(|| level.title_text.clone(), |block| plain(block));
    if text.len() <= DESCRIPTION_LENGTH {
        return text;
    }
    let mut short = String::new();
    for word in text.split(' ') {
        if short.len() + word.len() + 4 > DESCRIPTION_LENGTH {
            break;
        }
        short.push_str(word);
        short.push(' ');
    }
    format!("{}...", short.trim_end())
}

fn push_block(html: &mut String, block: Node<'_>, top: &str) {
    let options = markdown();
    let plugins = Plugins::default();
    format_document_with_formatter(block, &options, html, &plugins, format_node, top.to_owned())
        .expect("writing to a String cannot fail");
}

/// The library's HTML, apart from what a level shown inside another needs. `context.user` is the
/// way from the page to the site's address.
fn format_node<'a>(
    context: &mut Context<String>,
    node: Node<'a>,
    entering: bool,
) -> Result<ChildRendering, fmt::Error> {
    let value = &node.data().value;
    match value {
        NodeValue::Link(link) if entering => {
            if let Some(address) = link.url.strip_prefix(LEVEL_LINK) {
                let href = format!("{}{address}", context.user);
                let href = if href.is_empty() { "./" } else { &href };
                write!(context, "<a class=\"spec\" href=\"{href}\">")?;
                return Ok(ChildRendering::HTML);
            }
        }
        NodeValue::CodeBlock(code) if entering && code.info == "mermaid" => {
            context.write_str(
                "<figure class=\"diagram\" tabindex=\"0\" aria-label=\"Diagram\"><pre>",
            )?;
            context.escape(&code.literal)?;
            context.write_str("</pre></figure>\n")?;
            return Ok(ChildRendering::Skip);
        }
        NodeValue::CodeBlock(code) if entering => {
            context.write_str("<pre tabindex=\"0\"><code>")?;
            context.escape(&code.literal)?;
            context.write_str("</code></pre>\n")?;
            return Ok(ChildRendering::Skip);
        }
        // A phone shows a table's rows under each other, and a browser that lays a table out
        // another way no longer tells a screen reader that it is one, hence the roles.
        NodeValue::Table(_) if entering => {
            context.write_str("<table role=\"table\">\n")?;
            return Ok(ChildRendering::HTML);
        }
        NodeValue::TableRow(row) if entering => {
            if row.header {
                context.write_str("<thead role=\"rowgroup\"><tr role=\"row\">")?;
            } else {
                if node.previous_sibling().is_some_and(is_header) {
                    context.write_str("<tbody role=\"rowgroup\">\n")?;
                }
                context.write_str("<tr role=\"row\">")?;
            }
            return Ok(ChildRendering::HTML);
        }
        NodeValue::TableCell if entering => {
            if node.parent().is_some_and(is_header) {
                context.write_str("<th role=\"columnheader\">")?;
            } else {
                context.write_str("<td role=\"cell\">")?;
                let label = column_name(node);
                if !label.is_empty() {
                    context.write_str("<span class=\"column\" aria-hidden=\"true\">")?;
                    context.escape(&label)?;
                    context.write_str("</span>")?;
                }
            }
            return Ok(ChildRendering::HTML);
        }
        NodeValue::HtmlInline(html) if entering => {
            if html.starts_with("<br") {
                context.write_str("<br>")?;
            } else {
                context.escape(html)?;
            }
            return Ok(ChildRendering::Skip);
        }
        NodeValue::HtmlBlock(block) if entering => {
            context.write_str("<p>")?;
            context.escape(&block.literal)?;
            context.write_str("</p>\n")?;
            return Ok(ChildRendering::Skip);
        }
        NodeValue::CodeBlock(_) | NodeValue::HtmlInline(_) | NodeValue::HtmlBlock(_) => {
            return Ok(ChildRendering::Skip);
        }
        _ => {}
    }
    format_node_default(context, node, entering)
}

fn is_header(row: Node<'_>) -> bool {
    matches!(&row.data().value, NodeValue::TableRow(row) if row.header)
}

fn column_name(cell: Node<'_>) -> String {
    let column = cell.preceding_siblings().skip(1).count();
    let header = cell
        .parent()
        .and_then(|row| row.parent())
        .and_then(|table| table.first_child());
    header
        .and_then(|row| row.children().nth(column))
        .map_or_else(String::new, plain)
}
