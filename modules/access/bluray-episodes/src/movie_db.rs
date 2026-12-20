// SPDX-License-Identifier: GPL-2.0-or-later
//! Optional bonus labels. The path index is derived from https://github.com/TheDiscDb/data
//! (MIT, Copyright (c) 2021 Luke Foust, see TheDiscDb.LICENSE).
//! Only indexed paths leave the player. Never send local IDs, runtimes or free text.

use super::{get, normalized};
use serde_json::Value;
use std::collections::{BTreeMap, BTreeSet};
use std::fmt::Write;

const INDEX: &str = include_str!("movie_index.tsv");
const LIMIT: usize = 6;
type Labels = BTreeMap<u32, String>;

fn encode(segment: &str) -> String {
    let mut out = String::new();
    for byte in segment.bytes() {
        if byte.is_ascii_alphanumeric() || b"-._~".contains(&byte) {
            out.push(byte as char);
        } else {
            write!(out, "%{byte:02X}").unwrap();
        }
    }
    out
}

fn candidates(label: &str) -> Option<Vec<String>> {
    if label.len() > 256 || label.chars().any(char::is_control) {
        return None;
    }
    let key = normalized(label);
    let mut index = INDEX.lines();
    let commit = index.next()?;
    let mut found = Vec::new();
    let mut matched = None;
    for line in index {
        let mut parts = line.split('\t');
        let movie = parts.next()?;
        let (name, year) = movie.rsplit_once(" (")?;
        let title = normalized(name);
        if title.is_empty()
            || (key != title && key != format!("{title}{}", year.strip_suffix(')')?))
        {
            continue;
        }
        // An unqualified remake title must not select an arbitrary year.
        if matched.replace(movie).is_some_and(|old| old != movie) {
            return None;
        }
        let release = encode(parts.next()?);
        for disc in parts.next()?.split(',') {
            if found.len() >= LIMIT {
                return None; // A partial search could overlook a conflicting edition.
            }
            found.push(format!(
                "https://raw.githubusercontent.com/TheDiscDb/data/{commit}/data/movie/{}/{release}/disc{disc}.json",
                encode(movie)
            ));
        }
    }
    Some(found)
}

fn seconds(value: &str) -> Option<u32> {
    let mut fields = value.split(':');
    let h: u32 = fields.next()?.parse().ok()?;
    let m: u32 = fields.next()?.parse().ok()?;
    let s: u32 = fields.next()?.parse().ok()?;
    if h > 99 || m >= 60 || s >= 60 || fields.next().is_some() {
        return None;
    }
    Some(h * 3600 + m * 60 + s)
}

fn safe_title(name: &str) -> bool {
    !name.trim().is_empty()
        && name.len() <= 220
        && !name.contains(" | ")
        && !name.chars().any(|c| {
            c.is_control()
                || matches!(c,
            '<' | '>' | '\u{061c}' | '\u{200b}'..='\u{200f}' |
            '\u{2028}'..='\u{202e}' | '\u{2060}'..='\u{206f}' | '\u{feff}')
        })
}

fn match_disc(disc: &Value, local: &BTreeMap<u32, u32>) -> Option<Labels> {
    let titles = disc["Titles"].as_array()?;
    let mut matched = BTreeSet::new();
    let mut labels = Labels::new();
    let mut long = false;
    for entry in titles {
        let Some(stem) = entry["SourceFile"]
            .as_str()
            .and_then(|s| s.strip_suffix(".mpls"))
        else {
            continue; // Do not conflate raw clips or individual angles with playlists.
        };
        if stem.len() != 5 || !stem.bytes().all(|b| b.is_ascii_digit()) {
            continue;
        }
        let id = stem.parse::<u32>().ok()?;
        let Some(&length) = local.get(&id) else {
            continue;
        };
        let duration = seconds(entry["Duration"].as_str()?)?;
        if duration.abs_diff(length) > 1 || !matched.insert(id) {
            return None;
        }
        long |= length >= 600;
        let item = &entry["Item"];
        if item["Type"] == "Extra" {
            if let Some(name) = item["Title"].as_str().filter(|s| safe_title(s)) {
                labels.insert(id, name.trim().to_owned());
            }
        }
    }
    (matched.len() >= 3 && long).then_some(labels)
}

fn resolve(
    label: &str,
    lists: &[(u32, u32)],
    fetch: impl Fn(&str) -> Option<Value>,
) -> Option<Labels> {
    if !(3..=512).contains(&lists.len()) || !lists.iter().any(|&(_, len)| len >= 600) {
        return None;
    }
    let mut local = BTreeMap::new();
    for &(id, length) in lists {
        if id > 99999 || length == 0 || local.insert(id, length).is_some() {
            return None;
        }
    }
    let mut result = None;
    for path in candidates(label)? {
        let disc = fetch(&path)?;
        if let Some(labels) = match_disc(&disc, &local) {
            if result.as_ref().is_some_and(|old| old != &labels) {
                return None;
            }
            result = Some(labels);
        }
    }
    result
}

pub(super) fn lookup(label: &str, lists: &[(u32, u32)]) -> Labels {
    resolve(label, lists, |url| get(url, None)).unwrap_or_default()
}
