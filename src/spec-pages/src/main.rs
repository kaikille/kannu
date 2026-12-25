//! Makes web pages of a folder of Markdown specs. Every heading gets a page and an address of its
//! own, and `site/specs.js` opens the page behind a link under the text that links it.

mod page;
mod specs;

use std::path::{Path, PathBuf};
use std::{env, fs, process};

use comrak::Arena;

const USAGE: &str = "\
Usage: spec-pages <folder of Markdown> <new folder for the pages> --start <file.md>
         --name <the site's name> --address <where it will be served> --source <where the Markdown
         is shown> [--diagrams <mermaid.min.js>]";

fn main() {
    if let Err(message) = run(env::args().skip(1)) {
        eprintln!("spec-pages: {message}");
        process::exit(1);
    }
}

fn run(args: impl Iterator<Item = String>) -> Result<(), String> {
    let options = Options::parse(args)?;
    let texts = read_texts(&options.specs)?;
    let arena = Arena::new();
    let specs = specs::Specs::read(&arena, &texts, &options.start, &options.site.source)
        .map_err(|problems| problems.join("\n            "))?;

    if options.pages.exists() {
        return Err(format!("{} is there already", options.pages.display()));
    }
    for (path, html) in page::pages(&specs, &options.site) {
        write(&options.pages.join(path), html.as_bytes())?;
    }
    for (name, bytes) in page::ASSETS {
        write(&options.pages.join(name), bytes)?;
    }
    if let Some(diagrams) = &options.diagrams {
        let script = fs::read(diagrams).map_err(|error| told(diagrams, &error))?;
        write(&options.pages.join("mermaid.js"), &script)?;
    }
    println!(
        "spec-pages: {} levels of {} files",
        specs.levels.len(),
        texts.len()
    );
    Ok(())
}

struct Options {
    specs: PathBuf,
    pages: PathBuf,
    start: String,
    site: page::Site,
    diagrams: Option<PathBuf>,
}

impl Options {
    fn parse(mut args: impl Iterator<Item = String>) -> Result<Self, String> {
        let mut folders = Vec::new();
        let (mut start, mut name, mut address, mut source, mut diagrams) =
            (None, None, None, None, None);
        while let Some(arg) = args.next() {
            let option = match arg.as_str() {
                "--start" => &mut start,
                "--name" => &mut name,
                "--address" => &mut address,
                "--source" => &mut source,
                "--diagrams" => &mut diagrams,
                _ if arg.starts_with('-') => return Err(USAGE.to_owned()),
                _ => {
                    folders.push(PathBuf::from(arg));
                    continue;
                }
            };
            *option = Some(args.next().ok_or(USAGE)?);
        }
        let [specs, pages] = <[PathBuf; 2]>::try_from(folders).map_err(|_| USAGE)?;
        Ok(Self {
            specs,
            pages,
            start: start.ok_or(USAGE)?,
            site: page::Site {
                name: name.ok_or(USAGE)?,
                address: with_slash(address.ok_or(USAGE)?),
                source: with_slash(source.ok_or(USAGE)?),
            },
            diagrams: diagrams.map(PathBuf::from),
        })
    }
}

fn with_slash(mut address: String) -> String {
    if !address.ends_with('/') {
        address.push('/');
    }
    address
}

fn read_texts(folder: &Path) -> Result<Vec<(String, String)>, String> {
    let mut texts = Vec::new();
    for entry in fs::read_dir(folder).map_err(|error| told(folder, &error))? {
        let path = entry.map_err(|error| told(folder, &error))?.path();
        let name = path
            .file_name()
            .unwrap_or_default()
            .to_string_lossy()
            .into_owned();
        if name.ends_with(".md") {
            let text = fs::read_to_string(&path).map_err(|error| told(&path, &error))?;
            texts.push((name, text));
        }
    }
    texts.sort();
    Ok(texts)
}

fn write(path: &Path, bytes: &[u8]) -> Result<(), String> {
    if let Some(folder) = path.parent() {
        fs::create_dir_all(folder).map_err(|error| told(folder, &error))?;
    }
    fs::write(path, bytes).map_err(|error| told(path, &error))
}

fn told(path: &Path, error: &std::io::Error) -> String {
    format!("{}: {error}", path.display())
}
