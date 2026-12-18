// SPDX-License-Identifier: GPL-2.0-or-later
//! One bounded lookup per disc. stdout is a private pipe to the demuxer.
use regex::Regex;
use serde_json::Value;
use std::{
    collections::{BTreeMap, BTreeSet},
    env, fs,
    io::{self, Read},
    path::Path,
    thread,
    time::Duration,
};

mod movie_db;

type Catalog = BTreeMap<u32, (String, u32)>;
type List = Vec<(u32, u32)>;

fn series(label: &str) -> Option<(String, u32, u32)> {
    if label.len() > 256 || label.contains(['/', '\\', ':']) || label.chars().any(char::is_control)
    {
        return None;
    }
    let clean = label.replace(['_', '.', '-'], " ");
    let re=Regex::new(r"(?i)^(.+?)\s+(?:season|series|sesong|staffel|saison|temporada|s)\s*([0-9]{1,3})(?:\s*(?:disc|disk|bd|plate|d)\s*([0-9]{1,3}))?(?:\s+(?:uhd|blu ray|4k|b[0-9]{1,3}))*\s*$").ok()?;
    let m = re.captures(clean.trim())?;
    let title = m[1].split_whitespace().collect::<Vec<_>>().join(" ");
    // Match MKVCraft's abbreviated volume ID. The trailing B number
    // identifies a release, never an episode offset.
    let title = if title.eq_ignore_ascii_case("GOTUHD") {
        "Game of Thrones".to_owned()
    } else {
        title
    };
    let season = m[2].parse().ok()?;
    let disc = m.get(3).map_or(Some(0), |n| n.as_str().parse().ok())?;
    (season > 0 && !title.is_empty()).then_some((title, season, disc))
}

fn number(word: &str) -> Option<u32> {
    let words="one two three four five six seven eight nine ten eleven twelve thirteen fourteen fifteen sixteen seventeen eighteen nineteen twenty";
    words
        .split_whitespace()
        .position(|w| w.eq_ignore_ascii_case(word))
        .map(|n| n as u32 + 1)
        .or_else(|| word.parse().ok())
        .filter(|n| (1..=999).contains(n))
}

// Check both the heading and the play action. Constant pool order is unrelated
// to episode order. Never load classes, extract files or execute disc code.
fn actions(bytes: &[u8]) -> Option<Vec<u32>> {
    if !bytes.starts_with(&[0xca, 0xfe, 0xba, 0xbe]) {
        return None;
    }
    let (mut play, mut headings) = (BTreeSet::new(), BTreeSet::new());
    for (i, h) in bytes.windows(3).enumerate() {
        if h[0] != 1 || h[1] != 0 || !(9..=40).contains(&h[2]) {
            continue;
        }
        let Some(s) = bytes
            .get(i + 3..i + 3 + h[2] as usize)
            .and_then(|b| std::str::from_utf8(b).ok())
        else {
            continue;
        };
        if let Some(n) = s.strip_prefix("Play Episode ").and_then(number) {
            play.insert(n);
        }
        if let Some(n) = s
            .strip_prefix("Episode ")
            .and_then(|s| s.strip_suffix(':'))
            .and_then(number)
        {
            headings.insert(n);
        }
    }
    (play.len() >= 2 && play == headings).then(|| play.into_iter().collect())
}

fn menu(dir: &Path) -> Result<Option<Vec<u32>>, ()> {
    if !dir.is_absolute() || dir.is_symlink() {
        return Ok(None);
    }
    let Ok(entries) = fs::read_dir(dir) else {
        return Ok(None);
    };
    let mut jars = entries
        .take(512)
        .flatten()
        .filter(|e| {
            let name = e.file_name();
            let s = name.to_string_lossy();
            s.len() == 9
                && s.ends_with(".jar")
                && s.bytes().take(5).all(|c| c.is_ascii_digit())
                && e.file_type().is_ok_and(|t| t.is_file())
        })
        .collect::<Vec<_>>();
    jars.sort_by_key(|e| (e.file_name() != "00001.jar", e.file_name()));
    let mut answer = None;
    let mut budget = 8 * 1024 * 1024;
    for jar in jars.into_iter().take(8) {
        let Ok(file) = fs::File::open(jar.path()) else {
            continue;
        };
        if file.metadata().map_or(true, |m| m.len() > 2097152) {
            continue;
        }
        let mut raw = Vec::new();
        if file.take(2097153).read_to_end(&mut raw).is_err() || raw.len() > 2097152 {
            continue;
        }
        let Ok(mut zip) = zip::ZipArchive::new(io::Cursor::new(raw)) else {
            continue;
        };
        for i in 0..zip.len().min(2048) {
            let Ok(entry) = zip.by_index(i) else { continue };
            if !entry.name().ends_with(".class") || entry.size() > 524288 {
                continue;
            }
            if budget == 0 {
                return Err(());
            }
            let mut data = Vec::new();
            let ok = entry
                .take(budget.min(524289))
                .read_to_end(&mut data)
                .is_ok();
            budget -= data.len() as u64;
            if !ok || data.len() > 524288 {
                continue;
            }
            if let Some(nums) = actions(&data) {
                if answer.as_ref().is_some_and(|old| old != &nums) {
                    return Err(());
                }
                answer = Some(nums);
            }
        }
    }
    Ok(answer)
}

fn normalized(s: &str) -> String {
    s.chars()
        .filter(|c| c.is_alphanumeric())
        .flat_map(char::to_lowercase)
        .collect()
}
fn get(url: &str, token: Option<&str>) -> Option<Value> {
    let agent: ureq::Agent = ureq::Agent::config_builder()
        .timeout_global(Some(Duration::from_secs(5)))
        .max_redirects(0)
        .build()
        .into();
    let mut req = agent.get(url).header("User-Agent", "VLCCraft/1.0");
    if let Some(key) = token {
        req = req.header("Authorization", &format!("Bearer {key}"))
    }
    let mut response = req.call().ok()?;
    if response.status() != 200 {
        return None;
    }
    let bytes = response
        .body_mut()
        .with_config()
        .limit(4 * 1024 * 1024)
        .read_to_vec()
        .ok()?;
    serde_json::from_slice(&bytes).ok()
}
fn catalog(rows: &Value, season: u32, keys: (&str, &str)) -> Option<Catalog> {
    let mut out = Catalog::new();
    for r in rows.as_array()? {
        if r[keys.0].as_u64() != Some(season.into()) {
            continue;
        }
        let Some(n @ 1..=999) = r[keys.1].as_u64() else {
            continue;
        };
        let name = r["name"].as_str()?.trim();
        if name.is_empty() || name.len() > 220 || name.chars().any(char::is_control) {
            return None;
        }
        let minutes = r["runtime"].as_u64().unwrap_or_default().min(999) as u32;
        if out.insert(n as u32, (name.into(), minutes * 60)).is_some() {
            return None;
        }
    }
    (!out.is_empty()).then_some(out)
}

fn sources(title: &str, season: u32) -> Option<Vec<Catalog>> {
    let key = normalized(title);
    if key.is_empty() {
        return None;
    }
    let query = title
        .bytes()
        .map(|b| format!("%{b:02X}"))
        .collect::<String>();
    let hits = get(
        &format!("https://api.tvmaze.com/search/shows?q={query}"),
        None,
    )?;
    let mut shows = hits
        .as_array()?
        .iter()
        .map(|r| &r["show"])
        .filter(|s| s["name"].as_str().is_some_and(|s| normalized(s) == key));
    let show = shows.next()?;
    if shows.next().is_some() {
        return None;
    }
    let id = show["id"].as_u64()?;
    let imdb = show["externals"]["imdb"].as_str().filter(|s| {
        s.starts_with("tt")
            && (9..=14).contains(&s.len())
            && s[2..].bytes().all(|b| b.is_ascii_digit())
    });
    let mut catalogs = Vec::new();
    if let Some(c) = get(&format!("https://api.tvmaze.com/shows/{id}/episodes"), None)
        .and_then(|v| catalog(&v, season, ("season", "number")))
    {
        catalogs.push(c)
    }
    if let Some(imdb) = imdb {
        if let Some(v) = get(
            &format!("https://v3-cinemeta.strem.io/meta/series/{imdb}.json"),
            None,
        ) {
            let meta = &v["meta"];
            if meta["id"] == imdb && meta["name"].as_str().is_some_and(|n| normalized(n) == key) {
                if let Some(c) = catalog(&meta["videos"], season, ("season", "episode")) {
                    catalogs.push(c)
                }
            }
        }
        if let Ok(token) = env::var("VLCCRAFT_TMDB_TOKEN") {
            if let Some(v) = get(
                &format!("https://api.themoviedb.org/3/find/{imdb}?external_source=imdb_id"),
                Some(&token),
            ) {
                if let Some([show]) = v["tv_results"].as_array().map(Vec::as_slice) {
                    let id = show["id"].as_u64()?;
                    if let Some(c) = get(
                        &format!("https://api.themoviedb.org/3/tv/{id}/season/{season}"),
                        Some(&token),
                    )
                    .and_then(|v| {
                        catalog(&v["episodes"], season, ("season_number", "episode_number"))
                    }) {
                        catalogs.push(c)
                    }
                }
            }
        }
    }
    Some(catalogs)
}

fn mapping(
    mut lists: List,
    menu: Option<Vec<u32>>,
    disc: u32,
    books: &[Catalog],
) -> Option<Vec<(u32, u32, String)>> {
    let base = books.first()?;
    lists.sort_unstable();
    if let Some(nums) = &menu {
        if nums.len() != lists.len() {
            lists.retain(|(id, _)| (800..900).contains(id));
            if lists.len() != nums.len() {
                return None;
            }
        }
        if nums.windows(2).any(|w| w[1] != w[0] + 1) {
            return None;
        }
    }
    if lists.len() < 2 || lists.windows(2).any(|w| w[1].0 != w[0].0 + 1) {
        return None;
    }
    // Uniform scheduled time slots are not disc runtimes. Check once per season.
    let sources: Vec<_> = books
        .iter()
        .map(|book| {
            let mut times = book.values().map(|(_, t)| *t).filter(|&t| t > 0);
            let varied = times.next().is_some_and(|first| times.any(|t| t != first));
            (book, varied)
        })
        .collect();
    let mut candidates = Vec::new();
    'candidate: for &start in base.keys() {
        if let Some(nums) = &menu {
            if nums.first() != Some(&start) {
                continue;
            }
        } else if (disc == 1 && start != 1) || (disc > 1 && start == 1) {
            continue;
        }
        let (mut low, mut high) = (0, 0);
        for (i, &(_, seconds)) in lists.iter().enumerate() {
            let n = start + i as u32;
            let Some((title, _)) = base.get(&n) else {
                continue 'candidate;
            };
            let mut agree = 0;
            let (mut nearest, mut farthest) = (u32::MAX, 0);
            for &(book, varied) in &sources {
                if let Some((other, t)) = book.get(&n) {
                    if title != other && normalized(other) != normalized(title) {
                        continue 'candidate;
                    }
                    agree += 1;
                    if varied && *t > 0 {
                        let diff = t.abs_diff(seconds);
                        if diff > 120 {
                            continue 'candidate;
                        }
                        nearest = nearest.min(diff);
                        farthest = farthest.max(diff);
                    }
                }
            }
            if menu.is_none() && (agree < 2 || nearest == u32::MAX) {
                continue 'candidate;
            }
            if nearest != u32::MAX {
                low += nearest;
                high += farthest;
            }
        }
        candidates.push((low, high, start));
    }
    // Even the winner's worst score must beat every rival's best by 90 seconds.
    candidates.sort_unstable();
    let &(_, high, start) = candidates.first()?;
    if candidates.get(1).is_some_and(|other| other.0 < high + 90) {
        return None;
    }
    lists
        .into_iter()
        .enumerate()
        .map(|(i, (id, _))| {
            let n = start + i as u32;
            Some((id, n, base.get(&n)?.0.clone()))
        })
        .collect()
}

fn reviewed_extras(label: &str, lists: &[(u32, u32)]) -> BTreeMap<u32, String> {
    let mut names = BTreeMap::new();
    let key = normalized(label);
    for row in include_str!("movie_extras.tsv")
        .lines()
        .filter(|r| !r.starts_with('#'))
    {
        let fields: Vec<_> = row.split('\t').collect();
        let [movie, feature, runtime, playlist, seconds, title] = fields.as_slice() else {
            continue;
        };
        if *movie != key {
            continue;
        }
        let (Ok(feature), Ok(runtime), Ok(id), Ok(seconds)) = (
            feature.parse(),
            runtime.parse(),
            playlist.parse(),
            seconds.parse(),
        ) else {
            continue;
        };
        if lists.contains(&(feature, runtime)) && lists.contains(&(id, seconds)) {
            names.insert(id, title.to_string());
        }
    }
    names
}

// A reviewed disc signature is also usable without network metadata.
// Match the complete episode set, independent of libbluray title order.
// Durations include the eight-second lead-ins on this UHD edition.
fn reviewed_season(title: &str, season: u32, disc: u32, lists: &List) -> Option<Vec<(u32, u32, String)>> {
    if !title.eq_ignore_ascii_case("Game of Thrones") || (season, disc) != (1, 3) {
        return None;
    }
    let rows = [
        (800, 3470, 7, "You Win or You Die"),
        (801, 3491, 8, "The Pointy End"),
        (802, 3379, 9, "Baelor"),
    ];
    if !rows.iter().all(|&(id, seconds, _, _)| lists.contains(&(id, seconds))) {
        return None;
    }
    Some(rows.into_iter().map(|(id, _, n, text)| (id, n, text.to_owned())).collect())
}

fn resolve() -> Option<()> {
    let mut args = env::args().skip(1).peekable();
    let offline = args.peek().is_some_and(|v| v == "--player-offline");
    if offline || args.peek().is_some_and(|v| v == "--player") {
        args.next();
    }
    let label = args.next()?;
    let dir = args.next()?;
    let mut lists = List::new();
    for arg in args {
        let (id, len) = arg.split_once('=')?;
        let id = id.parse().ok()?;
        let len = len.parse().ok()?;
        if id > 99999
            || !(60..=43200).contains(&len)
            || lists.len() >= 128
            || lists.iter().any(|(n, _)| *n == id)
        {
            return None;
        }
        lists.push((id, len));
    }
    if lists.len() < 2 {
        return None;
    }
    let Some((title, season, disc)) = series(&label) else {
        let mut names = reviewed_extras(&label, &lists);
        if names.is_empty() && !offline {
            names = movie_db::lookup(&label, &lists);
        }
        for (id, name) in names {
            println!("{id:05}\t{name}");
        }
        return Some(());
    };
    lists.retain(|(_, len)| *len >= 600);
    if let Some(rows) = reviewed_season(&title, season, disc, &lists) {
        for (id, n, name) in rows {
            println!("{id:05}\tS{season:02}E{n:02} · {name}");
        }
        return Some(());
    }
    if offline || !(2..=32).contains(&lists.len()) {
        return None;
    }
    let nums = menu(Path::new(&dir)).ok()?;
    let books = sources(&title, season)?;
    eprintln!(
        "Matched {} season catalogs, menu episode count {}",
        books.len(),
        nums.as_ref().map_or(0, Vec::len)
    );
    let rows = mapping(lists, nums, disc, &books)?;
    for (id, n, label) in rows {
        println!("{id:05}\tS{season:02}E{n:02} · {label}");
    }
    Some(())
}

fn main() {
    if env::args().nth(1).as_deref() == Some("--index-license") {
        print!("{}", include_str!("TheDiscDb.LICENSE"));
        return;
    }
    // A closed control pipe means the player has stopped or changed discs.
    if matches!(
        env::args().nth(1).as_deref(),
        Some("--player" | "--player-offline")
    ) {
        thread::spawn(|| {
            let _ = io::stdin().read(&mut [0]);
            std::process::exit(2)
        });
    }
    thread::spawn(|| {
        thread::sleep(Duration::from_secs(18));
        std::process::exit(3)
    });
    if resolve().is_none() {
        std::process::exit(1)
    }
}

#[cfg(test)]
mod tests {
    #[test]
    fn reviewed_names_require_disc_feature_and_extra() {
        let rows = [(100, 8887), (201, 203), (301, 203), (202, 999)];
        let names = super::reviewed_extras("INCEPTION", &rows);
        assert_eq!(names.len(), 2);
        assert_eq!(names[&201], names[&301]);
        assert!(super::reviewed_extras("Other", &rows).is_empty());
        assert!(super::reviewed_extras("Inception", &rows[1..]).is_empty());
    }

    use super::*;

    fn episode_book() -> Catalog {
        [
            (1, ("First".into(), 1800)),
            (2, ("Second".into(), 2100)),
            (3, ("Third".into(), 2520)),
            (4, ("Fourth".into(), 2640)),
        ]
        .into()
    }

    #[test]
    fn disc_three_requires_all_three_matching_playlists() {
        let mut ids = vec![(801, 3491), (22, 130), (802, 3379), (800, 3470)];
        let rows = reviewed_season("Game of Thrones", 1, 3, &ids).unwrap();
        assert_eq!(rows[0], (800, 7, "You Win or You Die".into()));
        assert_eq!(rows[2].1, 9);
        assert!(reviewed_season("Game of Thrones", 1, 2, &ids).is_none());
        assert!(reviewed_season("Other", 1, 3, &ids).is_none());
        ids[0].1 += 1;
        assert!(reviewed_season("Game of Thrones", 1, 3, &ids).is_none());
    }

    #[test]
    fn parse_disc_labels_without_paths() {
        for title in [
            "Example S02D03",
            "Example_Season_2_Disc_3",
            "Example Sesong 2 Plate 3",
        ] {
            assert_eq!(series(title), Some(("Example".into(), 2, 3)));
        }
        assert_eq!(series("GOTUHD_S1_D3_B5"), Some(("Game of Thrones".into(), 1, 3)));
        assert_eq!(series("Example_S02D03_B12"), Some(("Example".into(), 2, 3)));
        assert!(series("GOTUHD_S1_D3_BAD").is_none());
        for title in ["Movie", "Disc 1", "Example S0D1", "E:/Private/Example S1D2"] {
            assert!(series(title).is_none());
        }
    }

    #[test]
    fn menu_requires_matching_headings() {
        let mut data = vec![0xca, 0xfe, 0xba, 0xbe];
        for word in [
            "Play Episode Four",
            "Episode Three:",
            "Play Episode Three",
            "Episode Four:",
        ] {
            data.extend_from_slice(&[1, 0, word.len() as u8]);
            data.extend_from_slice(word.as_bytes());
        }
        assert_eq!(actions(&data), Some(vec![3, 4]));
        data.pop();
        assert_eq!(actions(&data), None);
    }

    #[test]
    fn handles_bonuses_and_unordered_playlists() {
        let rows = mapping(
            vec![(801, 2641), (199, 3400), (800, 2520)],
            Some(vec![3, 4]),
            2,
            &[episode_book()],
        )
        .unwrap();
        assert_eq!(
            rows,
            vec![(800, 3, "Third".to_owned()), (801, 4, "Fourth".to_owned())]
        );
    }

    #[test]
    fn match_disc_two_using_independent_catalogs() {
        let lists = vec![(100, 2521), (101, 2642)];
        assert!(mapping(lists.clone(), None, 2, &[episode_book()]).is_none());
        assert_eq!(
            mapping(lists, None, 2, &[episode_book(), episode_book()]).unwrap()[0].1,
            3
        );
    }

    #[test]
    fn conflicting_names_and_ambiguous_sequences_stay_unlabelled() {
        let mut book = episode_book();
        book.get_mut(&4).unwrap().0 = "Different".into();
        assert!(mapping(
            vec![(800, 2520), (801, 2640)],
            Some(vec![3, 4]),
            2,
            &[episode_book(), book]
        )
        .is_none());
        let mut uniform = episode_book();
        for (_, t) in uniform.values_mut() {
            *t = 3600;
        }
        assert!(mapping(
            vec![(1, 3600), (2, 3600)],
            None,
            2,
            &[uniform.clone(), uniform]
        )
        .is_none());
        assert!(mapping(
            vec![(800, 1800), (801, 2520)],
            Some(vec![1, 3]),
            1,
            &[episode_book()]
        )
        .is_none());
    }

    #[test]
    fn conflicting_runtimes_cannot_be_hidden_by_catalog_order() {
        let mut conflicting = episode_book();
        conflicting.get_mut(&3).unwrap().1 += 180;
        let mut books = [conflicting, episode_book()];
        for _ in 0..2 {
            for menu in [None, Some(vec![3, 4])] {
                assert!(mapping(vec![(800, 2520), (801, 2640)], menu, 2, &books).is_none());
            }
            books.reverse();
        }
    }

    #[test]
    fn near_ties_stay_unlabelled_in_both_catalog_orders() {
        let mut first = episode_book();
        first.get_mut(&2).unwrap().1 = 2520;
        first.get_mut(&4).unwrap().1 = 2580;
        let mut second = first.clone();
        second.get_mut(&4).unwrap().1 = 2640;
        let mut books = [first, second];
        for _ in 0..2 {
            assert!(mapping(vec![(800, 2520), (801, 2535)], None, 2, &books).is_none());
            books.reverse();
        }
    }

    #[test]
    fn exact_margin_still_matches_with_a_uniform_schedule() {
        let mut book = episode_book();
        book.get_mut(&2).unwrap().1 = 2520;
        let mut schedule = book.clone();
        for (_, t) in schedule.values_mut() {
            *t = 3600;
        }
        let mut books = [book, schedule];
        for _ in 0..2 {
            // E2–3 differs by 15 seconds and E3–4 by 105.
            let rows = mapping(vec![(800, 2520), (801, 2535)], None, 2, &books).unwrap();
            assert_eq!(rows[0].1, 2);
            books.reverse();
        }
    }

    #[test]
    fn reject_duplicate_or_untrusted_labels() {
        let rows = serde_json::json!([{"season":1,"number":1,"name":"bad\nrow"}]);
        assert!(catalog(&rows, 1, ("season", "number")).is_none());
        let rows = serde_json::json!([{"season":1,"number":1,"name":"A"},{"season":1,"number":1,"name":"B"}]);
        assert!(catalog(&rows, 1, ("season", "number")).is_none());
    }
}
