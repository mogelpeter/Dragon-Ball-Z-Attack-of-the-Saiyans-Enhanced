//! dbzpack edit: the mod editor. A small web server that only this PC can reach (127.0.0.1, with a key made at the start) and a page (edit.html) the
//! browser shows. It reads the game files the installer made from the player's ROM and writes only into the mods folder. What can be said in a few
//! lines goes into the small text files of docs/MODS.md (texts/, tables/, scripts/, sprites/); drawings become whole files below data/.
use crate::{anim, bdat, chr, find_arm9, full_rgb, imp, multi, sbtext, script, slots, to_555, to_rgb};
use std::collections::BTreeMap;
use std::io::{Read, Write};
use std::net::{TcpListener, TcpStream};
use std::path::{Path, PathBuf};
use std::sync::{Arc, Mutex, OnceLock};
use std::time::{Duration, Instant};
use std::{env, fs, process::Command, thread};

const PAGE: &str = include_str!("edit.html");
const NOTE: &str = "# Written by the mod editor. It reads this file again, so you can change it by hand as well.\n";
const PEOPLE_MAX: usize = 6;                                   // a map has places for 32 figures; the game's own maps use the first 26
type Res<T> = Result<T, String>;

struct Ed { data: PathBuf, mods: PathBuf, game: PathBuf, arm9: Option<Vec<u8>>, key: String, once: Mutex<Option<String>>, port: u16, end: Mutex<Instant>, write: Mutex<()> }

// ---- small helpers
fn js(s: &str) -> String {
    let mut o = String::from("\"");
    for c in s.chars() { match c { '"' => o += "\\\"", '\\' => o += "\\\\", '\n' => o += "\\n", '\r' => o += "\\r", '\t' => o += "\\t", '<' => o += "\\u003c", c if (c as u32) < 0x20 || (0x7F..0xA0).contains(&(c as u32)) => o += &format!("\\u{:04x}", c as u32), c => o.push(c) } }
    o + "\""
}
fn list<T>(v: impl IntoIterator<Item = T>, f: impl Fn(T) -> String) -> String { format!("[{}]", v.into_iter().map(f).collect::<Vec<_>>().join(",")) }
fn base64(d: &[u8]) -> String {
    const A: &[u8; 64] = b"ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    let mut o = String::with_capacity(d.len() * 4 / 3 + 4);
    for c in d.chunks(3) { let n = (c[0] as u32) << 16 | (*c.get(1).unwrap_or(&0) as u32) << 8 | *c.get(2).unwrap_or(&0) as u32; for i in 0..4 { o.push(if i <= c.len() { A[(n >> (18 - 6 * i) & 63) as usize] as char } else { '=' }); } }
    o
}
fn hex(c: [u8; 3]) -> String { format!("{:02X}{:02X}{:02X}", c[0], c[1], c[2]) }
fn unhex(s: &str) -> Res<[u8; 3]> { let n = u32::from_str_radix(s, 16).ok().filter(|_| s.len() == 6).ok_or(format!("{s} is not a colour"))?; Ok([(n >> 16) as u8, (n >> 8) as u8, n as u8]) }
static MODS: OnceLock<PathBuf> = OnceLock::new();
/// A mod can come from anybody: a link inside it must not lead the editor to a file somewhere else. (The mod's folder itself may be a link, the player made that.)
fn no_link(p: &Path) -> Res<()> {
    let Some(rel) = MODS.get().and_then(|m| p.strip_prefix(m).ok()) else { return Ok(()) }; let mut at = MODS.get().unwrap().clone();
    for (i, c) in rel.components().enumerate() { at.push(c); if i > 0 && fs::symlink_metadata(&at).is_ok_and(|m| m.file_type().is_symlink()) { return Err(format!("{} is a link to another place: the editor does not follow it", at.display())); } }
    Ok(())
}
fn read(p: &Path) -> Res<Vec<u8>> { no_link(p)?; fs::read(p).map_err(|e| format!("{}: {e}", p.display())) }
fn read_opt(p: &Path) -> Res<Option<String>> { no_link(p)?; if p.is_file() { String::from_utf8(read(p)?).map(Some).map_err(|_| format!("{} is not UTF-8 text", p.display())) } else { Ok(None) } }
/// first beside the old file, then in its place: a full disk never leaves half a file
fn save(p: &Path, d: &[u8]) -> Res<()> {
    let err = |e: std::io::Error| format!("{}: {e}", p.display());
    no_link(p)?; fs::create_dir_all(p.parent().unwrap()).map_err(err)?; let t = p.with_extension("new~"); if fs::symlink_metadata(&t).is_ok() { fs::remove_file(&t).map_err(err)?; }
    fs::OpenOptions::new().write(true).create_new(true).open(&t).and_then(|mut f| f.write_all(d)).map_err(err)?; fs::rename(&t, p).map_err(err)
}
fn gone(p: &Path) -> Res<()> { no_link(p)?; if p.exists() { fs::remove_file(p).map_err(|e| format!("{}: {e}", p.display())) } else { Ok(()) } }
/// a path of the game: plain names between slashes, nothing that leaves the folder
fn good(p: &str) -> Res<&str> {
    let ok = !p.is_empty() && p.len() < 200 && p.split('/').all(|n| !n.is_empty() && n.len() < 100 && !n.starts_with('.') && !n.ends_with(['.', ' ']) && n.chars().all(|c| c.is_ascii_alphanumeric() || "_-. ~#()".contains(c)));
    if ok { Ok(p) } else { Err(format!("\"{p}\" is not a usable name")) }
}
fn files(dir: &Path, rel: &str, out: &mut Vec<(String, u64)>) {
    let Ok(rd) = fs::read_dir(dir) else { return }; let mut v: Vec<_> = rd.flatten().collect(); v.sort_by_key(|e| e.file_name());
    for e in v {
        let Ok(t) = e.file_type() else { continue }; let n = format!("{rel}{}", e.file_name().to_string_lossy());   // (links are left out)
        if t.is_dir() { files(&e.path(), &format!("{n}/"), out); } else if t.is_file() { out.push((n, e.metadata().map_or(0, |m| m.len()))); }
    }
}
/// a line "colour [palette:]number = RRGGBB" of sprites/*.txt, if the sprite has this palette
fn colour(l: &str, pals: usize) -> Option<(usize, usize, [u8; 3])> {
    let w: Vec<&str> = l.split('#').next()?.split_whitespace().collect(); if w.len() != 4 || !matches!(w[0], "colour" | "color") || w[2] != "=" { return None; }
    let (p, i) = w[1].split_once(':').unwrap_or(("0", w[1])); let (p, i) = (p.parse().ok()?, i.parse().ok()?); if p < pals && (1..16).contains(&i) { Some((p, i, unhex(w[3]).ok()?)) } else { None }
}
/// beside a mod's file: only its changes, as a shared mod has them
fn diff_of(p: &Path) -> PathBuf { let mut s = p.as_os_str().to_owned(); s.push(".diff"); s.into() }
fn flat(p: &str) -> String { p.replace('/', "-") }

struct Req { q: BTreeMap<String, String>, body: Vec<u8> }
impl Req {
    fn s(&self, k: &str) -> Res<&str> { self.q.get(k).map(|s| s.as_str()).ok_or(format!("{k} is missing")) }
    fn n(&self, k: &str) -> Res<usize> { self.s(k)?.parse().map_err(|_| format!("{k} is not a number")) }
    fn text(&self) -> Res<&str> { std::str::from_utf8(&self.body).map_err(|_| "not UTF-8".into()) }
}

impl Ed {
    fn mod_dir(&self, r: &Req) -> Res<PathBuf> {
        let id = r.s("mod")?;                                  // (any name a folder has, but only one that is there)
        fs::read_dir(&self.mods).into_iter().flatten().flatten().find(|e| e.file_name().to_str() == Some(id)).map(|e| e.path()).filter(|d| d.join("mod.ini").is_file()).ok_or(format!("there is no mod \"{id}\""))
    }
    /// the game's file, and the mod's own instead of it if it has one
    fn file(&self, r: &Req) -> Res<(Option<Vec<u8>>, Option<Vec<u8>>, PathBuf)> {
        let p = good(r.s("path")?)?; let own = self.mod_dir(r)?.join("data").join(p); let g = self.data.join(p);
        let d = diff_of(&own); let mine = if own.is_file() { Some(read(&own)?) } else if d.is_file() { let c = read(&d)?; Some(crate::diff::apply(&c, &read(&self.data.join(good(crate::diff::base(&c)?)?))?)?) } else { None };
        Ok((if g.is_file() { Some(read(&g)?) } else { None }, mine, own))
    }
    fn current(&self, r: &Req) -> Res<(Vec<u8>, bool)> { let (g, o, _) = self.file(r)?; let own = o.is_some(); o.or(g).map(|d| (d, own)).ok_or("there is no such file".into()) }
    /// the languages the release can play: both hold the folders of all six, but the USA release reads only US and the European one never does
    fn langs(&self) -> Vec<String> { let usa = self.data.parent().and_then(|d| fs::read(d.join("header.bin")).ok()).is_some_and(|h| h.get(12..16) == Some(b"BRPE")); let mut v: Vec<String> = fs::read_dir(self.data.join("script")).into_iter().flatten().flatten().filter(|e| e.path().is_dir()).map(|e| e.file_name().to_string_lossy().to_string()).filter(|n| n.len() == 2 && n.chars().all(|c| c.is_ascii_uppercase()) && (n == "US") == usa).collect(); v.sort(); v }
    fn lang<'a>(&self, r: &'a Req) -> Res<&'a str> { let l = r.s("lang")?; if self.langs().iter().any(|x| x == l) { Ok(l) } else { Err("no such language".into()) } }

    /// what the maps are called: the scripts of the world maps name a place, then its map
    fn places(&self) -> BTreeMap<String, String> {
        let mut m = BTreeMap::new(); let l = self.langs(); let Some(l) = l.iter().find(|l| *l == "EN" || *l == "US").or(l.first()) else { return m }; let d = self.data.join("script").join(l).join("cf"); let mut v = vec![]; files(&d, "", &mut v);
        for t in v.iter().filter_map(|f| sbtext::read(&fs::read(d.join(&f.0)).ok()?).ok()) {
            let mut name = String::new();
            for s in &t.strings {
                let s = sbtext::to_line(s); let b = s.as_bytes();
                if b.len() == 8 && b[5] == b'_' && b[..3].iter().all(|c| c.is_ascii_lowercase()) && b[3].is_ascii_digit() { if !name.is_empty() { m.entry(s[..3].to_string()).or_insert(name.clone()); } }
                else if s.starts_with(|c: char| c.is_uppercase()) && !s.contains(|c: char| c.is_ascii_digit() || "_:<".contains(c)) { name = s; }
            }
        }
        m
    }
    /// the language the player has chosen in the game
    fn playing(&self) -> &'static str {
        let t = fs::read(self.game.join("settings.ini")).unwrap_or_default(); let t = String::from_utf8_lossy(&t);
        match t.lines().filter_map(|l| l.split_once('=')).find(|(k, _)| k.trim() == "language").map_or("", |(_, v)| v.trim()) { "french" => "FR", "german" => "GR", "italian" => "IT", "spanish" => "SP", _ => "EN" }
    }
    fn info(&self) -> Res<String> {
        let mut mods: Vec<PathBuf> = fs::read_dir(&self.mods).into_iter().flatten().flatten().map(|e| e.path()).filter(|p| p.join("mod.ini").is_file()).collect(); mods.sort();
        Ok(format!("{{\"langs\":{},\"lang\":\"{}\",\"play\":{},\"places\":{{{}}},\"mods\":{}}}", list(self.langs(), |l| js(&l)), self.playing(), self.exe().is_some(), self.places().iter().map(|(k, v)| format!("{}:{}", js(k), js(v))).collect::<Vec<_>>().join(","), list(mods, |p| {
            let t = fs::read(p.join("mod.ini")).map(|b| String::from_utf8_lossy(&b).to_string()).unwrap_or_default();
            let get = |k: &str| t.lines().filter_map(|l| l.split_once('=')).filter(|(a, _)| a.trim() == k).map(|(_, b)| b.trim()).collect::<Vec<_>>().join(" ");
            format!("{{\"id\":{},\"name\":{},\"author\":{},\"version\":{},\"description\":{}}}", js(&p.file_name().unwrap().to_string_lossy()), js(&get("name")), js(&get("author")), js(&get("version")), js(&get("description")))
        })))
    }
    fn new_mod(&self, r: &Req) -> Res<String> {
        let line = |k: &str| r.s(k).map(|s| s.chars().filter(|c| !c.is_control()).take(300).collect::<String>().trim().to_string());
        let name = line("name")?; if name.is_empty() { return Err("The mod needs a name.".into()); }
        let id: String = name.to_lowercase().chars().map(|c| if c.is_ascii_alphanumeric() { c } else { '-' }).collect::<String>().split('-').filter(|s| !s.is_empty()).collect::<Vec<_>>().join("-");
        let id = if id.is_empty() { "my-mod".to_string() } else { id.chars().take(40).collect() }; let d = self.mods.join(&id);
        if d.exists() { return Err(format!("There is a mod \"{id}\" already. Take another name.")); }
        save(&d.join("mod.ini"), format!("name = {name}\nversion = 1.0\nauthor = {}\ndescription = {}\n", line("author")?, line("description")?).as_bytes())?;
        Ok(format!("{{\"id\":{}}}", js(&id)))
    }
    fn list_files(&self, r: &Req) -> Res<String> {
        let mut v = vec![]; for d in ["btl", "fld", "etc", "menu", "ef"] { files(&self.data.join(d), &format!("{d}/"), &mut v); }
        let mut own = vec![]; files(&self.mod_dir(r)?, "", &mut own); own.retain(|f| !f.0.ends_with("new~"));
        for (p, n) in &own { if let Some(p) = p.strip_prefix("data/") { let p = p.strip_suffix(".diff").unwrap_or(p); if !v.iter().any(|f| f.0.eq_ignore_ascii_case(p)) { v.push((p.to_string(), *n)); } } }
        v.retain(|f| good(&f.0).is_ok() && f.0.rsplit_once('.').is_some_and(|x| matches!(x.1, "chr" | "imp" | "img" | "map" | "bst" | "ima" | "a")));
        Ok(format!("{{\"files\":{},\"own\":{}}}", list(&v, |f| js(&f.0)), list(&own, |f| format!("[{},{}]", js(&f.0), f.1))))
    }

    // ---- sprites
    fn colours(&self, r: &Req) -> Res<PathBuf> { Ok(self.mod_dir(r)?.join("sprites").join(format!("editor-{}.txt", flat(good(r.s("path")?)?)))) }
    fn sprite(&self, r: &Req) -> Res<(Vec<u8>, bool)> {          // with the colours of the editor's small file, if that is all that was changed
        let (mut d, mut own) = self.current(r)?;
        if let Some(t) = read_opt(&self.colours(r)?)? {
            own = true; let mut c = chr::decode(&d)?;
            let n = c.pals.len(); for (p, i, v) in t.lines().filter_map(|l| colour(l, n)) { c.pals[p][i] = to_555([v[0], v[1], v[2], 255]); }
            d = chr::encode(&d, &c);
        }
        Ok((d, own))
    }
    fn get_chr(&self, r: &Req) -> Res<String> {
        let (d, own) = self.sprite(r)?; let c = chr::decode(&d)?; let a = anim::read(&d).unwrap_or_default();
        let tiles: String = c.tiles.iter().flat_map(|t| t.iter().map(|&v| char::from_digit(v as u32, 16).unwrap())).collect();
        let a = list(&a, |f| list(f, |f| format!("{{\"t\":{},\"w\":{},\"p\":{},\"m\":{}}}", f.time, f.wide, list(&f.parts, |p| format!("[{},{},{},{},{},{},{}]", p.x, p.y, p.tile, p.size, p.flip_x as u8, p.flip_y as u8, p.glass as u8)),
            list(&f.marks, |m| { let (i, x, y) = anim::mark(m); format!("[{i},{x},{y},{}]", m[0]) }))));
        Ok(format!("{{\"own\":{own},\"pals\":{},\"tiles\":\"{tiles}\",\"anims\":{a}}}", list(&c.pals, |p| list(p, |&w| js(&hex(to_rgb(w)))))))
    }
    /// body: a line with all colours, a line with all tiles (a digit per pixel), then the animations as text. `as`: a new sprite's path
    fn put_chr(&self, r: &Req) -> Res<String> {
        let (g, _, own) = self.file(r)?; let (now, _) = self.current(r)?; let t = r.text()?; let mut l = t.splitn(3, '\n');
        let (cols, px, an) = (l.next().unwrap_or(""), l.next().unwrap_or(""), l.next().unwrap_or(""));
        let old = chr::decode(&now)?; let v = cols.split_whitespace().map(unhex).collect::<Res<Vec<_>>>()?;
        if v.len() != old.pals.len() * 16 { return Err("the number of colours does not fit".into()); }
        let px = px.bytes().map(|b| (b as char).to_digit(16).map(|v| v as u8)).collect::<Option<Vec<u8>>>().filter(|p| p.len() % 64 == 0 && p.len() / 64 >= old.tiles.len() && p.len() / 64 <= old.tiles.len().max(2560)).ok_or("the tiles are not complete")?;
        let mut c = chr::Chr { pals: old.pals.clone(), tiles: px.chunks(64).map(|t| t.try_into().unwrap()).collect() };
        for (i, v) in v.iter().enumerate() { if i % 16 == 0 { continue; } let w = to_555([v[0], v[1], v[2], 255]); let o = &mut c.pals[i / 16][i % 16]; if *o & 0x7FFF != w { *o = w; } }
        let mut d = chr::encode(&now, &c);
        if let Ok(was) = anim::read(&now) { let a = anim::from_text(an, c.tiles.len())?; if a.len() < was.len() { return Err("an animation is missing: the game asks for them by number".into()); } if a != was { d = anim::write(&d, &a)?; if anim::read(&d)? != a { return Err("internal error: the animations do not read back the same".into()); } } }
        if let Ok(n) = r.s("as") {
            let n = good(n)?; if !n.ends_with(".chr") || self.data.join(n).exists() || self.mod_dir(r)?.join("data").join(n).exists() || diff_of(&self.mod_dir(r)?.join("data").join(n)).exists() { return Err("There is a sprite of this name already. Take another name.".into()); }
            save(&self.mod_dir(r)?.join("data").join(n), &d)?; return Ok("{\"how\":\"a new sprite\"}".into());
        }
        let small = self.colours(r)?; let head = format!("{NOTE}[{}]", r.s("path")?);
        let more: String = read_opt(&small)?.unwrap_or_default().lines().filter(|l| colour(l, old.pals.len()).is_none() && !head.lines().any(|h| h == l.trim_end())).map(|l| format!("{}\n", l.trim_end())).collect();      // what was added by hand stays
        if let Some(g) = &g {
            let o = chr::decode(g)?; let same = chr::encode(g, &chr::Chr { pals: c.pals.clone(), tiles: o.tiles.clone() }) == d;
            if same {                                         // only colours: a few lines instead of a whole file of the game
                let mut t = format!("{head}\n"); let mut n = 0;
                for (p, (a, b)) in c.pals.iter().zip(&o.pals).enumerate() { for i in 0..16 { if a[i] & 0x7FFF != b[i] & 0x7FFF { t += &format!("colour {p}:{i} = {}\n", hex(to_rgb(a[i]))); n += 1; } } }
                if n > 0 || !more.is_empty() { save(&small, (t + &more).as_bytes())?; } else { gone(&small)?; }
                gone(&own)?; gone(&diff_of(&own))?; return Ok(format!("{{\"how\":\"{n} colours\"}}"));
            }
        }
        save(&own, &d)?; if more.is_empty() { gone(&small)?; } else { save(&small, format!("{head}\n{more}").as_bytes())?; } Ok("{\"how\":\"the whole sprite\"}".into())
    }

    // ---- pictures, faces, grounds
    fn pick(d: &[u8], n: Option<usize>) -> Res<(Vec<u8>, bool)> { match n { None => Ok((d.to_vec(), false)), Some(n) => multi::split(d).and_then(|v| v.into_iter().nth(n)).map(|e| (e.1, multi::is_bst(d))).ok_or("the file has no such picture".into()) } }
    fn pic(&self, d: &[u8], face: bool) -> Res<imp::Pic> { if face { multi::face(self.arm9.as_deref(), d) } else { imp::decode(self.arm9.as_deref(), d) } }
    fn get_pic(&self, r: &Req) -> Res<String> {
        let (d, own) = self.current(r)?;
        if r.s("n").is_err() { if let Some(v) = multi::split(&d) { return Ok(format!("{{\"own\":{own},\"names\":{},\"sprites\":{}}}", list(&v, |e| js(&e.0)), v.iter().any(|e| chr::is_chr(&e.1)))); } }
        let (e, face) = Self::pick(&d, r.n("n").ok())?; let p = self.pic(&e, face)?; let (base, total) = slots(&p);
        Ok(format!("{{\"own\":{own},\"at\":[{},{}],\"w\":{},\"h\":{},\"base\":{base},\"total\":{total},\"map\":{},\"pal\":{},\"px\":\"{}\"}}", if face { e[0] as i8 } else { 0 }, if face { e[1] as i8 } else { 0 }, p.w, p.h, imp::ground(self.arm9.as_deref(), &e).is_ok(), list(full_rgb(&p), |c| js(&hex(c))), base64(&p.px)))
    }
    /// body: 3 bytes for every colour, then a byte for every pixel
    fn put_pic(&self, r: &Req) -> Res<String> {
        let (d, _) = self.current(r)?; let n = r.n("n").ok(); let (e, face) = Self::pick(&d, n)?; let old = self.pic(&e, face)?; let (base, total) = slots(&old);
        if r.body.len() != total * 3 + old.px.len() { return Err("the picture has another size than the game's".into()); }
        let (c, px) = r.body.split_at(total * 3); if px.iter().any(|&p| p as usize >= total) { return Err("a colour number is too big".into()); }
        let mut pal = old.pal.clone(); for (i, w) in pal.iter_mut().enumerate().skip(face as usize) { let k = (base + i) * 3; let v = to_555([c[k], c[k + 1], c[k + 2], 255]); if *w & 0x7FFF != v { *w = v; } }
        let new = if face { multi::new_face(self.arm9.as_deref(), &e, &pal, px)? } else { imp::encode(self.arm9.as_deref(), &e, &pal, px)? };
        let back = self.pic(&new, face)?; if back.px != px || back.pal != pal { return Err("internal error: the picture does not read back the same".into()); }
        let new = match n { None => new, Some(n) => { let mut v: Vec<Vec<u8>> = multi::split(&d).unwrap().into_iter().map(|e| e.1).collect(); v[n] = new; multi::join(&d, &v)? } };
        save(&self.file(r)?.2, &new)?; Ok("{\"how\":\"the picture\"}".into())
    }
    fn get_ground(&self, r: &Req) -> Res<String> { Ok(format!("{{\"px\":\"{}\"}}", base64(&imp::ground(self.arm9.as_deref(), &self.current(r)?.0)?))) }
    fn put_ground(&self, r: &Req) -> Res<String> { let d = imp::set_ground(self.arm9.as_deref(), &self.current(r)?.0, &r.body)?; save(&self.file(r)?.2, &d)?; Ok("{\"how\":\"the ground\"}".into()) }
    fn reset(&self, r: &Req) -> Res<String> { let own = self.mod_dir(r)?.join("data").join(good(r.s("path")?)?); gone(&own)?; gone(&diff_of(&own))?; gone(&self.colours(r)?)?; Ok("{}".into()) }

    // ---- texts: texts/<language>/editor.txt
    fn own_texts(&self, r: &Req) -> Res<(PathBuf, Vec<String>)> { let p = self.mod_dir(r)?.join("texts").join(self.lang(r)?).join("editor.txt"); let t = read_opt(&p)?.unwrap_or_default(); Ok((p, t.trim_start_matches('\u{feff}').lines().map(|l| l.trim_end_matches('\r').to_string()).collect())) }
    /// what a line of a texts file is, read as the game reads it: a script's name, or a number and its text
    fn section(l: &str) -> Option<&str> { l.strip_prefix('[').map(|l| l.rsplit_once(']').map_or(l, |x| x.0)) }
    fn entry(l: &str) -> Option<(usize, &str)> { let (n, v) = l.split_once('=')?; Some((n.trim().parse().ok()?, v.strip_prefix(' ').unwrap_or(v))) }
    fn get_texts(&self, r: &Req) -> Res<String> {
        let mut own: BTreeMap<String, BTreeMap<usize, String>> = BTreeMap::new(); let mut cur = String::new();
        for l in self.own_texts(r)?.1 { if let Some(s) = Self::section(&l) { cur = s.replace('\\', "/"); } else if let Some((n, v)) = Self::entry(&l) { own.entry(cur.clone()).or_default().insert(n, v.to_string()); } }
        let dir = self.data.join("script").join(self.lang(r)?); let mut v = vec![]; files(&dir, "", &mut v); let mut o = vec![];
        for (p, _) in v.iter().filter(|f| f.0.ends_with(".sb")) {
            let Ok(t) = sbtext::read(&read(&dir.join(p))?) else { continue }; let mine = own.get(p);
            let s: Vec<String> = t.strings.iter().enumerate().filter(|(_, s)| !sbtext::is_note(s)).map(|(i, s)| format!("[{i},{}{}]", js(&sbtext::to_line(s)), mine.and_then(|m| m.get(&i)).map_or(String::new(), |m| format!(",{}", js(m))))).collect();
            if !s.is_empty() { o.push(format!("[{},[{}]]", js(p), s.join(","))); }
        }
        Ok(format!("[{}]", o.join(",")))
    }
    fn put_text(&self, r: &Req) -> Res<String> {
        let (p, mut m) = self.own_texts(r)?; let s = good(r.s("script")?)?.to_string(); let n = r.n("n")?; let v = r.text()?;
        let t = sbtext::read(&read(&self.data.join("script").join(self.lang(r)?).join(&s))?)?; let old = t.strings.get(n).ok_or("the script has no such text")?;
        if v.contains(['\n', '\r']) { return Err("a text is one line; <n> is a new line in the game".into()); }
        let new = sbtext::from_line(v)?; if new.len() > 2000 { return Err("the text is too long".into()); }
        // only this line changes, all others stay as they are
        let mut at = None; let mut end = None; let mut inside = false;
        for (i, l) in m.iter().enumerate() { if let Some(x) = Self::section(l) { inside = x.replace('\\', "/") == s; if inside { end = Some(i + 1); } } else if inside && !l.trim().is_empty() { end = Some(i + 1); if Self::entry(l).is_some_and(|e| e.0 == n) { at = Some(i); } } }
        if m.is_empty() { m.push(NOTE.trim_end().into()); }
        let line = format!("{n} = {v}"); let same = &new == old;
        match (at, end) { (Some(i), _) if same => { m.remove(i); } (Some(i), _) => m[i] = line, _ if same => {} (None, Some(i)) => m.insert(i, line), _ => m.extend([String::new(), format!("[{s}]"), line]) }
        if !m.iter().any(|l| Self::entry(l).is_some()) { return gone(&p).map(|_| "{}".into()); }
        save(&p, (m.join("\n") + "\n").as_bytes())?; Ok("{}".into())
    }

    // ---- battle values: tables/<table>.tsv, texts of tables in tables/<language>/
    fn tables(&self, r: &Req) -> Res<Vec<bdat::Table>> {
        let l = self.lang(r)?; let d = self.data.join("btl/bdat"); let mut v = vec![]; files(&d, "", &mut v);
        let f = v.iter().find(|f| f.0.to_lowercase() == format!("{}/bdat.bin", l.to_lowercase())).or(v.iter().find(|f| f.0.ends_with("bdat.bin"))).ok_or("the battle data was not found")?; bdat::read(&read(&d.join(&f.0))?)
    }
    fn table_file(&self, r: &Req, name: &str, text: bool) -> Res<PathBuf> { let d = self.mod_dir(r)?.join("tables"); let f = format!("{}.tsv", good(name)?); Ok(if text { d.join(self.lang(r)?).join(f) } else { d.join(f) }) }
    fn own_cells(p: &Path) -> Res<Vec<Vec<String>>> { Ok(read_opt(p)?.unwrap_or_default().trim_start_matches('\u{feff}').lines().filter(|l| !l.trim().is_empty() && !l.starts_with('#')).map(|l| l.trim_end_matches('\r').split('\t').map(String::from).collect()).collect()) }
    fn get_table(&self, r: &Req) -> Res<String> {
        let all = self.tables(r)?; let Ok(name) = r.s("table") else { return Ok(list(&all, |t| format!("[{},{}]", js(&t.name), t.rows.len()))) };
        let t = all.iter().find(|t| t.name == name).ok_or("no such table")?; let cols: Vec<&bdat::Field> = t.fields.iter().filter(|f| f.kind != bdat::Kind::None).collect();
        let text = |t: &str, i: i64| all.iter().find(|x| x.name == t).and_then(|x| x.rows.get(usize::try_from(i).ok()?)).and_then(|r| r.iter().find_map(|v| if let bdat::Value::Str(s) = v { Some(sbtext::to_line(s)) } else { None })).unwrap_or_default();
        let names = match name { "enemy_param" | "boss_param" | "player_param" => "character_name", "Use_Item" => "use_item_mes", "Key_Item" => "key_item_mes", "Pt_Eqp" => "pt_eqp_mes", "Btl_Acc" => "btl_acc_mes", n if n.starts_with("skill_") || n.starts_with("passive_") => "btl_mes_BLAST", _ => "" };
        let at = cols.iter().position(|f| f.name == "name_id" || f.name == "name"); let label = |row: &Vec<bdat::Value>| match at.map(|i| &row[i]) { Some(bdat::Value::Int(n)) if !names.is_empty() => text(names, n - 1), _ => String::new() };
        let mut own = vec![]; for lang in [false, true] { let c = Self::own_cells(&self.table_file(r, name, lang)?)?; if let Some((h, rows)) = c.split_first() { for w in rows { for (i, v) in w.iter().enumerate().skip(1) { if !v.is_empty() && i < h.len() { own.push(format!("[{},{},{}]", js(&w[0]), js(&h[i]), js(v))); } } } } }
        Ok(format!("{{\"cols\":{},\"rows\":{},\"own\":[{}]}}", list(&cols, |f| { let (a, b) = f.kind.range(); format!("[{},{a},{b},{}]", js(&f.name), f.kind == bdat::Kind::Str) }),
            list(&t.rows, |row| format!("[{},{}]", js(&label(row)), row.iter().map(|v| match v { bdat::Value::Int(n) => n.to_string(), bdat::Value::Str(s) => js(&sbtext::to_line(s)) }).collect::<Vec<_>>().join(","))), own.join(",")))
    }
    fn put_cell(&self, r: &Req) -> Res<String> {
        let all = self.tables(r)?; let name = r.s("table")?; let t = all.iter().find(|t| t.name == name).ok_or("no such table")?; let col = r.s("col")?; let f = t.fields.iter().find(|f| f.name == col && f.kind != bdat::Kind::None).ok_or("no such column")?;
        let row = r.s("row")?; if row != "*" && row.parse::<usize>().ok().filter(|&n| n <= t.rows.len()).is_none() { return Err("no such line".into()); }
        let v = r.text()?.trim(); let text = f.kind == bdat::Kind::Str && col != "file";            // (a sprite's name is the same in every language)
        if col == "file" && !v.is_empty() && !(v.starts_with("ene") && (4..=15).contains(&v.len()) && v.chars().all(|c| c.is_ascii_alphanumeric() || c == '_')) { return Err("The name of a sprite in btl/ene: it begins with ene and has at most 15 letters.".into()); }
        if v.contains(['\t', '\n', '\r']) { return Err("no tabs or new lines, please".into()); }
        if text { sbtext::from_line(v)?; } else if !v.is_empty() && col != "file" {
            let num = |s: &str| s.parse::<f64>().ok().filter(|x| x.is_finite() && !s.contains(['e', 'E'])); let (lo, hi) = f.kind.range();
            let ok = if let Some(s) = v.strip_prefix('*') { num(s).is_some_and(|x| x >= 0.0) } else if let Some(s) = v.strip_prefix('/') { num(s).is_some_and(|x| x > 0.0) } else if let Some(s) = v.strip_prefix("+=").or(v.strip_prefix("-=")) { s.parse::<u32>().is_ok() } else { v.parse::<i64>().is_ok_and(|n| n >= lo && n <= hi) };
            if !ok { return Err(format!("{col}: a number from {lo} to {hi}, or *2, /2, +=5, -=5")); }
        }
        let p = self.table_file(r, name, text)?; let mut c = Self::own_cells(&p)?; if c.is_empty() { c.push(vec!["row".into()]); }
        let k = c[0].iter().position(|h| h == col).unwrap_or_else(|| { c[0].push(col.into()); c[0].len() - 1 });
        let i = c.iter().skip(1).position(|w| w[0].trim() == row).map_or_else(|| { let i = if row == "*" { 1 } else { c.len() }; c.insert(i, vec![row.into()]); i }, |i| i + 1);      // the game goes from top to bottom: a new * comes first, so that single lines win
        if c[i].len() <= k { c[i].resize(k + 1, String::new()); } c[i][k] = v.into();
        let keep: Vec<usize> = (0..c[0].len()).filter(|&j| j == 0 || c.iter().skip(1).any(|w| w.get(j).is_some_and(|x| !x.is_empty()))).collect(); let mut head = c.remove(0); head = keep.iter().map(|&j| head[j].clone()).collect();
        let rows: Vec<Vec<String>> = c.iter().map(|w| keep.iter().map(|&j| w.get(j).cloned().unwrap_or_default()).collect::<Vec<_>>()).filter(|w| w.iter().skip(1).any(|x| !x.is_empty())).collect();
        if rows.is_empty() { gone(&p)?; return Ok("{}".into()); }
        let mut o = head.join("\t") + "\n"; for w in rows { o += &(w.join("\t") + "\n"); } save(&p, o.as_bytes())?; Ok("{}".into())
    }

    // ---- scripts as text
    fn script_path(&self, s: &str, lang: Option<&str>) -> Res<PathBuf> { let s = good(s)?; let l = self.langs(); let p = self.data.join("script").join(lang.or(l.first().map(|l| l.as_str())).ok_or("the scripts were not found")?).join(format!("{s}.sb")); if p.is_file() { Ok(p) } else { Err(format!("the game has no script {s}")) } }
    fn listing(&self, s: &str, lang: Option<&str>) -> Res<String> { script::list(&read(&self.script_path(s, lang)?)?, &format!("script/*/{s}.sb"), false).map(|x| x.0) }
    fn get_script(&self, r: &Req) -> Res<String> {
        let Ok(s) = r.s("script") else { let p = self.script_path("cf0/kam/kam01_00", None)?; let d = p.ancestors().nth(3).unwrap(); let mut v = vec![]; files(d, "", &mut v); return Ok(list(v.iter().filter_map(|f| f.0.strip_suffix(".sb")), js)); };
        let own = read_opt(&self.mod_dir(r)?.join("scripts").join(format!("editor-{}.txt", flat(good(s)?))))?; Ok(format!("{{\"game\":{},\"own\":{}}}", js(&self.listing(s, Some(self.lang(r)?))?), js(&own.unwrap_or_default())))
    }
    fn put_script(&self, r: &Req) -> Res<String> {
        let s = r.s("script")?; self.script_path(s, None)?; let p = self.mod_dir(r)?.join("scripts").join(format!("editor-{}.txt", flat(s))); let t = r.text()?;
        if t.trim().is_empty() { gone(&p)?; } else { save(&p, t.replace("\r\n", "\n").as_bytes())?; } Ok("{}".into())
    }

    // ---- people and doors: editor/people.tsv is what the editor reads, scripts/editor-people.txt what the game does
    fn get_people(&self, r: &Req) -> Res<String> { Ok(js(&read_opt(&self.mod_dir(r)?.join("editor").join("people.tsv"))?.unwrap_or_default())) }
    fn put_people(&self, r: &Req) -> Res<String> {
        let d = self.mod_dir(r)?; let (p, s) = (d.join("editor").join("people.tsv"), d.join("scripts").join("editor-people.txt")); let t = r.text()?;
        let t: String = t.lines().filter(|l| !l.trim().is_empty()).map(|l| format!("{}\n", l.trim_end_matches('\r'))).collect();
        if t.is_empty() { gone(&p)?; gone(&s)?; } else { let c = people(r.s("mod")?, &t, |m| self.listing(m, None))?; save(&s, c.as_bytes())?; save(&p, t.as_bytes())?; } Ok("{}".into())
    }

    fn drop_file(&self, r: &Req) -> Res<String> {
        let d = self.mod_dir(r)?; let p = r.s("file")?; let mut all = vec![]; files(&d, "", &mut all); if !all.iter().any(|f| f.0 == p) { return Err("the mod has no such file".into()); } if p == "mod.ini" { return Err("mod.ini has to stay".into()); } gone(&d.join(p))?;
        if p == "editor/people.tsv" { gone(&d.join("scripts/editor-people.txt"))?; } else if p == "scripts/editor-people.txt" { gone(&d.join("editor/people.tsv"))?; } Ok("{}".into())
    }
    fn exe(&self) -> Option<PathBuf> { ["dbz.exe", "dbz"].iter().map(|n| self.game.join(n)).find(|p| p.is_file()) }
    fn play(&self) -> Res<String> { let e = self.exe().ok_or("the game was not found next to the editor")?; Command::new(&e).current_dir(&self.game).spawn().map_err(|x| format!("{}: {x}", e.display()))?; Ok("{}".into()) }

    fn answer(&self, post: bool, path: &str, r: &Req) -> Res<String> {
        let _one = if post { Some(self.write.lock().unwrap_or_else(|e| e.into_inner())) } else { None };
        match (post, path) {
            (false, "info") => self.info(), (true, "mod") => self.new_mod(r), (false, "files") => self.list_files(r), (true, "drop") => self.drop_file(r),
            (false, "chr") => self.get_chr(r), (true, "chr") => self.put_chr(r), (false, "pic") => self.get_pic(r), (true, "pic") => self.put_pic(r),
            (false, "ground") => self.get_ground(r), (true, "ground") => self.put_ground(r), (true, "reset") => self.reset(r),
            (false, "texts") => self.get_texts(r), (true, "text") => self.put_text(r), (false, "table") => self.get_table(r), (true, "cell") => self.put_cell(r),
            (false, "script") => self.get_script(r), (true, "script") => self.put_script(r), (false, "people") => self.get_people(r), (true, "people") => self.put_people(r),
            (true, "play") => self.play(), (true, "folder") => { open(&self.mod_dir(r)?.to_string_lossy()); Ok("{}".into()) } (false, "ping") | (true, "bye") => Ok("{}".into()),
            _ => Err("the editor does not know this".into()),
        }
    }
}

/// The script for the people and doors of a mod. Lines, with tabs: "person", map, kind, sprite, colours, x, y, direction, name, text, what follows
/// (none, fight, ask), enemy; "door", map, x, y, radius, goal, x, y, direction. Every map's script calls one of its functions EventSet... when the
/// map is there; ours are added behind each of them.
fn people(id: &str, t: &str, listing: impl Fn(&str) -> Res<String>) -> Res<String> {
    // two mods on one map: names of their own, and figures that begin at another number
    let h = id.bytes().fold(2166136261u32, |h, b| (h ^ b as u32).wrapping_mul(16777619)); let (me, first) = (format!("ed_{h:08x}"), h as usize % PEOPLE_MAX);
    let mut maps: BTreeMap<&str, (Vec<String>, Vec<String>, usize, usize)> = BTreeMap::new();
    for (no, l) in t.lines().enumerate() {
        let w: Vec<&str> = l.split('\t').collect(); let err = |m: &str| format!("line {}: {m}", no + 1);
        let int = |i: usize, lo: i32, hi: i32| w.get(i).and_then(|v| v.parse::<i32>().ok()).filter(|v| *v >= lo && *v <= hi).ok_or(err(&format!("value {i} must be a number from {lo} to {hi}")));
        let name = |i: usize| w.get(i).copied().filter(|n| !n.is_empty() && n.len() <= 24 && n.chars().all(|c| c.is_ascii_alphanumeric() || c == '_')).ok_or(err("a name has letters that do not go"));
        let say = |i: usize| -> Res<String> { let s = w.get(i).copied().unwrap_or("").replace('"', "'"); if s.contains('\\') { return Err(err("no \\ in texts, please")); } if sbtext::from_line(&s).map_err(|e| err(&e))?.len() > 900 { return Err(err("the text is too long: make two people of it")); } Ok(s) };
        let map = good(w.get(1).ok_or(err("the map is missing"))?)?; let m = maps.entry(map).or_default();
        match w[0] {
            "person" => {
                if m.2 == PEOPLE_MAX { return Err(format!("{map}: at most {PEOPLE_MAX} new people fit on a map")); }
                let (id, f) = (26 + (m.2 + first) % PEOPLE_MAX, format!("{me}_talk{}", m.2 + 1)); m.2 += 1; let (kind, x, y, dir) = (int(2, 0, 3)?, int(5, 0, 4095)?, int(6, 0, 4095)?, int(7, 0, 3)?);
                m.0.push(format!("    CharaSet({id}, {kind}, \"{}\", {}, 0, {x}, {y}, {dir}, 10, 0, 0)\n", name(3)?, int(4, 0, 15)?)); let (who, text) = (say(8)?, say(9)?); if text.is_empty() { if w.get(10).is_some_and(|v| *v == "ask" || *v == "fight") { return Err(err("a person who fights must say something first")); } continue; }
                m.0.push(format!("    Eve.Id(1200, &{f}, {id}, 20, 1, 1)\n")); let mut c = format!("function {f}:\n    TalkStart({id}, 1, 0)\n    Talk.Msg(0, \"{who}\", \"{text}\")\n");
                let (ask, fight) = (w.get(10) == Some(&"ask"), w.get(10).is_some_and(|v| *v == "ask" || *v == "fight")); let pad = if ask { "    " } else { "" };
                if ask { c += "    if Talk.YesNo(-1) == 0:\n"; } if ask || !fight { c += &format!("    {pad}Talk.Close()\n"); } else { c += "    Talk.Close()\n"; }
                if fight {
                    let e = int(11, 1, 400)?; c += &format!("    {pad}btl.SetEnemyPartyInit()\n    {pad}btl.SetEnemyParty(0, 0, {e}, 0, 0, 0, {e}, -1, -1, -1, -1, -1, 43, 16777217, none)\n    {pad}Cf.Encount(38, 0)\n    {pad}while btl.IsBattle() == 1:\n    {pad}    wait 1\n    {pad}@BGM\n");
                    if ask { c += "    else:\n        Talk.Close()\n"; }
                }
                m.1.push(c + &format!("    TalkEnd({id}, 1)\n    stop &{f}\n"));           // (without the stop the game stays in the talk)
            }
            "door" => {
                m.3 += 1; if m.3 > 8 { return Err(format!("{map}: at most 8 new doors")); } let f = format!("{me}_door{}", m.3); let goal = good(w.get(5).ok_or(err("the goal is missing"))?)?; listing(goal).map_err(|_| err("the goal is no map of the game"))?;
                m.0.push(format!("    Eve.Point(1200, &{f}, 0, {}, {}, {}, 0)\n", int(2, 0, 4095)?, int(3, 0, 4095)?, int(4, 4, 100)?));
                m.1.push(format!("function {f}:\n    MapJump(\"{}\", 0, {}, {}, {})\n    stop &{f}\n", goal.rsplit('/').next().unwrap(), int(6, 0, 4095)?, int(7, 0, 4095)?, int(8, 0, 3)?));
            }
            _ => return Err(err("person or door expected")),
        }
    }
    let mut o = NOTE.replace("It reads this file again, so you can change it by hand as well.", "It is made from editor/people.tsv: changes here are lost when the editor saves.");
    for (map, (set, fns, ..)) in &maps {
        let g = listing(map)?; let ev: Vec<&str> = g.lines().filter_map(|l| l.strip_prefix("replace ")?.strip_suffix(':')).filter(|n| n.starts_with("EventSet")).collect();
        if ev.is_empty() || !g.contains("\nreplace CharaSet:") || !g.contains("\nreplace TalkStart:") { return Err(format!("{map}: this map has a script of another kind, nobody can be put there")); }
        let bgm = g.split("\nreplace main").skip(1).find_map(|m| m.split("Sound.BGM(").nth(1)?.split(')').next()?.parse::<u32>().ok());       // the music comes back after a fight
        o += &format!("\n[script/*/{map}.sb]\n"); for e in ev { o += &format!("replace {e}:\n    original()\n    {me}_people()\n"); } o += &format!("function {me}_people:\n"); for s in set { o += s; }
        for l in fns.iter().flat_map(|f| f.split_inclusive('\n')) { if l.trim() != "@BGM" { o += l; } else if let Some(b) = bgm { o += &l.replace("@BGM", &format!("Sound.BGM({b})")); } }
    }
    Ok(o)
}

fn unpercent(s: &str) -> String {
    let b = s.as_bytes(); let mut o = vec![]; let mut i = 0;
    while i < b.len() { if b[i] == b'%' { if let Some(v) = s.get(i + 1..i + 3).and_then(|h| u8::from_str_radix(h, 16).ok()) { o.push(v); i += 3; continue; } } o.push(if b[i] == b'+' { b' ' } else { b[i] }); i += 1; }
    String::from_utf8_lossy(&o).to_string()
}
fn send(s: &mut TcpStream, code: &str, kind: &str, body: &[u8]) -> std::io::Result<()> {
    s.write_all(format!("HTTP/1.1 {code}\r\nContent-Type: {kind}; charset=utf-8\r\nContent-Length: {}\r\nCache-Control: no-store\r\nX-Content-Type-Options: nosniff\r\nX-Frame-Options: DENY\r\nReferrer-Policy: no-referrer\r\nContent-Security-Policy: default-src 'none'; script-src 'unsafe-inline'; style-src 'unsafe-inline'; img-src data: blob:; connect-src 'self'\r\nConnection: close\r\n\r\n", body.len()).as_bytes())?;
    s.write_all(body)?; s.flush()
}
fn serve(ed: &Ed, s: &mut TcpStream) -> std::io::Result<()> {
    s.set_read_timeout(Some(Duration::from_secs(20)))?; let mut b = vec![]; let mut buf = [0u8; 65536];
    let end = loop { let n = s.read(&mut buf)?; if n == 0 { return Ok(()); } b.extend_from_slice(&buf[..n]); if let Some(i) = b.windows(4).position(|w| w == b"\r\n\r\n") { break i; } if b.len() > 32768 { return Ok(()); } };
    let head = String::from_utf8_lossy(&b[..end]).to_string(); let mut lines = head.lines(); let first: Vec<&str> = lines.next().unwrap_or("").split(' ').collect(); if first.len() < 2 { return Ok(()); }
    let h: BTreeMap<String, String> = lines.filter_map(|l| l.split_once(':')).map(|(a, b)| (a.trim().to_lowercase(), b.trim().to_string())).collect();
    let n: usize = h.get("content-length").and_then(|v| v.parse().ok()).unwrap_or(0); if n > 32 << 20 { return send(s, "413 Too Large", "text/plain", b"too big"); }
    let mut body = b.split_off(end + 4); while body.len() < n { let k = s.read(&mut buf)?; if k == 0 { return Ok(()); } body.extend_from_slice(&buf[..k]); } body.truncate(n);
    // other pages in the browser must not be able to use this: the address must be ours, and every question needs the key only our page knows
    let host = h.get("host").map_or("", |s| s.as_str()); if host != format!("127.0.0.1:{}", ed.port) && host != format!("localhost:{}", ed.port) { return send(s, "403 Forbidden", "text/plain", b"no"); }
    let (path, q) = first[1].split_once('?').unwrap_or((first[1], "")); let q: BTreeMap<String, String> = q.split('&').filter_map(|p| p.split_once('=')).map(|(a, b)| (a.to_string(), unpercent(b))).collect();
    if path == "/" { return send(s, "200 OK", "text/html", PAGE.as_bytes()); }          // (the page alone holds nothing and can do nothing)
    let Some(api) = path.strip_prefix("/api/") else { return send(s, "404 Not Found", "text/plain", b"") };
    // the address, which other programs may see, holds a word that works once: the page gets the real key for it
    if api == "start" && first[0] == "POST" {
        let mut once = ed.once.lock().unwrap_or_else(|e| e.into_inner()); if once.is_none() || h.get("x-key") != once.as_ref() { return send(s, "403 Forbidden", "text/plain", b"no"); }
        *once = None; return send(s, "200 OK", "application/json", js(&ed.key).as_bytes());
    }
    if h.get("x-key") != Some(&ed.key) { return send(s, "403 Forbidden", "text/plain", b"no"); }
    *ed.end.lock().unwrap_or_else(|e| e.into_inner()) = Instant::now() + Duration::from_secs(if api == "bye" { 60 } else { 12 * 3600 });      // a minute after the page was closed (a reload comes back at once)
    match ed.answer(first[0] == "POST", api, &Req { q, body }) { Ok(t) => send(s, "200 OK", "application/json", t.as_bytes()), Err(e) => send(s, "400 Bad Request", "text/plain", e.as_bytes()) }
}

/// a page or folder in the program the PC has for it
fn open(what: &str) {
    let r = if cfg!(windows) { if what.starts_with("http") { Command::new("rundll32").args(["url.dll,FileProtocolHandler", what]).spawn() } else { Command::new("explorer").arg(what).spawn() } } else { Command::new(if cfg!(target_os = "macos") { "open" } else { "xdg-open" }).arg(what).spawn() };
    if let Err(e) = r { eprintln!("could not open {what}: {e}"); }
}

/// dbzpack edit [game folder] [--no-browser]
pub fn run(folder: Option<PathBuf>, browser: bool) -> Res<()> {
    let mut at: Vec<PathBuf> = folder.clone().into_iter().collect();
    if folder.is_none() { if let Some(d) = env::current_exe().ok().and_then(|e| e.parent().map(|p| p.to_path_buf())) { at.push(d); } if let Ok(d) = env::current_dir() { at.push(d.join("game")); at.push(d); } }
    let (game, data) = at.iter().find_map(|g| ["data/data", "extracted/data", "data", "../extracted/data"].iter().map(|d| g.join(d)).find(|d| d.join("btl").is_dir() && d.join("script").is_dir()).map(|d| (g.clone(), d)))
        .ok_or("the game's files were not found: start the editor in the folder of the installed game (where dbz.exe is), or name that folder: dbzpack edit <game folder>")?;
    let mods = game.join("mods"); fs::create_dir_all(&mods).map_err(|e| format!("{}: {e}", mods.display()))?;
    let l = TcpListener::bind(("127.0.0.1", 0)).map_err(|e| format!("cannot open a port on this PC: {e}"))?; let port = l.local_addr().map_err(|e| e.to_string())?.port();
    let _ = MODS.set(mods.clone()); let word = || -> String { (0..2).map(|_| { use std::hash::{BuildHasher, Hasher}; format!("{:016x}", std::collections::hash_map::RandomState::new().build_hasher().finish()) }).collect() }; let (key, once) = (word(), word());      // (random: the system seeds it)
    let ed = Arc::new(Ed { arm9: find_arm9(None, &data), data, mods, game, key, once: Mutex::new(Some(once.clone())), port, end: Mutex::new(Instant::now() + Duration::from_secs(600)), write: Mutex::new(()) });
    let url = format!("http://127.0.0.1:{port}/?key={once}"); println!("The mod editor is open in your browser: {url}\nIt ends by itself a minute after the page was closed."); if browser { open(&url); }
    let e = ed.clone(); thread::spawn(move || loop { thread::sleep(Duration::from_secs(20)); if Instant::now() > *e.end.lock().unwrap_or_else(|e| e.into_inner()) { let _one = e.write.lock(); std::process::exit(0); } });
    for s in l.incoming().flatten() { let ed = ed.clone(); let mut s = s; thread::spawn(move || { let _ = serve(&ed, &mut s); }); }
    Ok(())
}
