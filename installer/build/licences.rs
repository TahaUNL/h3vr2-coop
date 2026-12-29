//! The licences of everything that is linked into the program, as each library brings them with it.

use serde_json::Value;
use std::collections::{BTreeMap, BTreeSet};
use std::path::{Path, PathBuf};
use std::process::Command;
use std::{env, fs};

fn output(program: &str, arguments: &[&str]) -> String {
    let come = Command::new(program).args(arguments).output().unwrap_or_else(|e| panic!("{program}: {e}"));
    assert!(come.status.success(), "{program} {arguments:?}: {}", String::from_utf8_lossy(&come.stderr));
    String::from_utf8(come.stdout).unwrap()
}

/// Each text once, with all those whose it is. Most libraries bring one of the same few.
#[derive(Default)]
struct Texts(Vec<(String, String, Vec<String>)>);

impl Texts {
    fn add(&mut self, whose: &str, text: &str) {
        let key = text.split_whitespace().collect::<Vec<_>>().join(" ");
        match self.0.iter_mut().find(|t| t.0 == key) {
            Some((.., all)) if all.iter().any(|w| w == whose) => {}
            Some((.., all)) => all.push(whose.into()),
            None => self.0.push((key, text.replace('\r', "").trim_matches('\n').into(), vec![whose.into()])),
        }
    }
}

/// The libraries that end up in the program: not those that only help to build it.
fn linked(about: &Value) -> BTreeSet<&str> {
    let nodes: BTreeMap<&str, &Value> = about["resolve"]["nodes"].as_array().unwrap().iter().map(|n| (n["id"].as_str().unwrap(), n)).collect();
    let (mut found, mut next) = (BTreeSet::new(), vec![about["resolve"]["root"].as_str().unwrap()]);
    while let Some(id) = next.pop() {
        for d in nodes[id]["deps"].as_array().unwrap() {
            let normal = d["dep_kinds"].as_array().unwrap().iter().any(|k| k["kind"].is_null());
            let id = d["pkg"].as_str().unwrap();
            if normal && found.insert(id) {
                next.push(id);
            }
        }
    }
    found
}

/// The files with a licence in the folder of a library, and in a folder of such a name in it.
fn licence_files(folder: &Path) -> Vec<PathBuf> {
    let is_licence = |p: &PathBuf| {
        let name = p.file_name().unwrap().to_string_lossy().to_uppercase();
        ["LICENCE", "LICENSE", "COPYING", "COPYRIGHT", "NOTICE", "UNLICENSE"].iter().any(|n| name.starts_with(n))
    };
    let inside = |folder: &Path| fs::read_dir(folder).into_iter().flatten().flatten().map(|e| e.path()).collect::<Vec<_>>();
    let mut files: Vec<PathBuf> = inside(folder).into_iter().filter(is_licence).flat_map(|p| if p.is_dir() { inside(&p) } else { vec![p] }).filter(|p| p.is_file()).collect();
    files.sort();
    files
}

fn plain(html: &str) -> String {
    [("&lt;", "<"), ("&gt;", ">"), ("&quot;", "\""), ("&#39;", "'"), ("&#x27;", "'"), ("&amp;", "&")].iter().fold(html.into(), |text: String, (from, to)| text.replace(from, to))
}

/// Rust's own library, out of the page that comes with the compiler. It names the libraries for all systems, not only those that are used here.
fn of_rust_itself(texts: &mut Texts) {
    let page = Path::new(output(&env::var("RUSTC").unwrap(), &["--print", "sysroot"]).trim()).join("share/doc/rust/COPYRIGHT-library.html");
    let page = fs::read_to_string(&page).unwrap_or_else(|e| panic!("{}: {e}", page.display()));
    for part in page.split("<h3>").skip(1) {
        let (name, rest) = part.split_once("</h3>").unwrap();
        let name = plain(name).trim_start_matches(|c: char| !c.is_alphanumeric()).trim().to_string();
        for text in rest.split("<pre>").skip(1) {
            texts.add(&format!("{name} in Rust's own library"), &plain(text.split("</pre>").next().unwrap()));
        }
    }
}

/// The licence of this project, what it says of others (with all that is built into the files that the program carries), and then the libraries, each with its
/// licence.
pub fn collect(own: &str, of_others: &str) -> String {
    let about = output(&env::var("CARGO").unwrap(), &["metadata", "--locked", "--format-version", "1", "--filter-platform", &env::var("TARGET").unwrap()]);
    let about: Value = serde_json::from_str(&about).unwrap();
    let linked = linked(&about);
    let (mut texts, mut table, mut without) = (Texts::default(), String::new(), Vec::new());
    let mut packages: Vec<&Value> = about["packages"].as_array().unwrap().iter().filter(|p| linked.contains(p["id"].as_str().unwrap())).collect();
    packages.sort_by_key(|p| p["name"].as_str().unwrap());
    for p in packages {
        let word = |key: &str| p[key].as_str().unwrap_or_default();
        table += format!("{:<40} {:<42} {}", format!("{} {}", word("name"), word("version")), word("license"), word("repository")).trim_end();
        table += "\n";
        let files = licence_files(Path::new(word("manifest_path")).parent().unwrap());
        if files.is_empty() {
            without.push(word("name"));
        }
        for f in files {
            texts.add(word("name"), &String::from_utf8_lossy(&fs::read(f).unwrap()));
        }
    }
    of_rust_itself(&mut texts);

    let line = "=".repeat(120);
    let mut all = format!(
        "The licence of what is ours in this program, the mod included: PolyForm Noncommercial 1.0.0. What others have made keeps its own licence, further below.\n\n{own}\n{line}\n\n{of_others}\n{line}\n\n\
         adb.exe, AdbWinApi.dll and AdbWinUsbApi.dll of Google's Android SDK Platform-Tools 37.0.3 are in the program as well (Apache License 2.0). \
         The program lays their NOTICE.txt beside them.\n\n{line}\n\nThe Rust libraries in the program, with the licence that each one names, and where its source is. None of them has been changed.\n\n{table}\n\
         Rust's own library: MIT OR Apache-2.0, The Rust Project Developers (https://thanks.rust-lang.org), https://github.com/rust-lang/rust\n\n\
         Their licences follow, as they come with them; above each stands whose it is. These name theirs and bring no file with it: {}.\n",
        without.join(", ")
    );
    for (_, text, whose) in texts.0 {
        all += &format!("\n{line}\n{}\n{line}\n\n{text}\n", whose.join(", "));
    }
    all.replace('\r', "")
}
