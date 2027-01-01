//! dbzpack: turns the game's pictures (dIMG / dIMP / dMAP) into PNG files and the texts of its scripts into a text file, and the
//! edited files back into the game's formats, for mods (docs/MODS.md). Works on files you extracted from your own ROM; it never
//! reads or writes the ROM itself.
mod anim;
mod bdat;
mod chr;
mod diff;
mod edit;
mod imp;
mod multi;
mod png;
mod sbtext;
mod script;

use std::{env, fs, path::{Path, PathBuf}, process::exit};

const USAGE: &str = "dbzpack - pictures and texts of the game to PNG / text and back (for mods)

  dbzpack edit [game folder]                          the mod editor: sprites, pictures, maps, people, texts, battle values and scripts
                                                      in your browser (it runs on this PC only)

  dbzpack unpack <game file or folder> <out folder>   every dIMG / dIMP / dMAP picture to a PNG (folders keep their layout); files with
                                                      several pictures (.bst faces, .ima, .a) to a folder of PNGs, which pack takes too
  dbzpack pack <original game file> <picture.png> <new file>
                                                      the PNG back into the game's format (same size as the original)
  dbzpack info <game file>                            kind, size and colours of a picture
      Sprites (dCHR: .chr files of characters, enemies, objects, menu icons) go the same way: unpack writes their tiles
      as a sheet (16 tiles per row, in the file's order) with all their palettes in the PNG's palette; pack writes the
      edited tiles and palettes back (the animation data is kept; rows added below are new tiles).
  dbzpack frames <sprite.chr> <frames.txt or folder>   its animations as text, or drawn as pictures into a folder
  dbzpack frames-pack <frames.txt> <sprite.chr> <out.chr>
  dbzpack script <script file or folder> <out.txt or folder> [--notes]
                                                      what the scripts (.sb) do, as text a mod can change (docs/MODS.md, Scripts)
  dbzpack texts <script file or folder> <texts.txt>   the texts of every script (.sb) into one text file (UTF-8)
  dbzpack texts-pack <texts.txt> <script folder> <out folder>
                                                      scripts whose texts you changed, written to <out folder> (same paths)
  dbzpack bdat <bdat.bin> <out folder>                the battle database (enemies, bosses, players, items, skills, battle and
                                                      menu texts) as one tab-separated table per kind (.tsv, UTF-8)
  dbzpack bdat-pack <tsv folder> <original bdat.bin> <new bdat.bin>
                                                      the edited tables back into the game's format

  --palette N         sprites: show the sheet with palette N (0 = first; some sprites have up to 16, e.g. colour
                      variants or one per menu icon). For pack: the palette an RGB PNG's colours are matched to.
  --arm9 <arm9.bin>   the game program from your ROM (needed for dIMP / dMAP). Found by itself in the game's data folder
                      (next to dbz.exe: data/arm9.bin; in a development tree: extracted/arm9.bin).

A palette PNG (as unpack writes it) keeps its colour numbers. Any other PNG is matched colour by colour to the original's
palette; new colours take palette entries the original picture does not use. Fully transparent pixels become colour 0.
A few small pictures bring only 32 colours (they go to palette entries 224..255); their other colours come from the game's
shared palette and show as grey in the PNG: they can be used but not changed.";

fn die(msg: impl AsRef<str>) -> ! { eprintln!("dbzpack: {}", msg.as_ref()); exit(1) }

fn find_arm9(given: Option<PathBuf>, near: &Path) -> Option<Vec<u8>> {
    if let Some(p) = given { return Some(fs::read(&p).unwrap_or_else(|e| die(format!("{}: {e}", p.display())))); }
    let mut cands: Vec<PathBuf> = Vec::new();
    let abs = fs::canonicalize(near).unwrap_or(near.to_path_buf());
    for a in abs.ancestors() { cands.push(a.join("arm9.bin")); }
    if let Ok(exe) = env::current_exe() {
        if let Some(d) = exe.parent() { for a in d.ancestors().take(3) { cands.push(a.join("data/arm9.bin")); cands.push(a.join("extracted/arm9.bin")); } }
    }
    if let Ok(cwd) = env::current_dir() { cands.push(cwd.join("extracted/arm9.bin")); cands.push(cwd.join("data/arm9.bin")); cands.push(cwd.join("game/data/arm9.bin")); }
    cands.iter().find_map(|p| fs::read(p).ok())
}

fn to_rgb(w: u16) -> [u8; 3] {
    let c = |s: u16| ((w >> s & 31) as u32 * 255 / 31) as u8;
    [c(0), c(5), c(10)]
}
fn to_555(c: [u8; 4]) -> u16 {
    let q = |v: u8| (v as u16 * 31 + 127) / 255;
    q(c[0]) | q(c[1]) << 5 | q(c[2]) << 10
}

/// The picture's colours as 8-bit (or 4-bit) palette entries: (first entry the file's palette goes to, number of entries).
/// Pictures with fewer than 256 colours of 8 bits (some dIMP) put their palette at the end (224..255 for 32 colours);
/// the entries before it are the game's shared palette (not in the file).
fn slots(p: &imp::Pic) -> (usize, usize) {
    if p.kind == "dBST" { return (0, p.pal.len()); }
    let total = if p.kind == "dIMG" && p.pal.len() == 16 { 16 } else { 256 };
    (total - p.pal.len(), total)
}
/// The full palette of a picture as RGB; shared entries (not in the file) are a grey ramp.
fn full_rgb(p: &imp::Pic) -> Vec<[u8; 3]> {
    let (base, total) = slots(p);
    (0..total).map(|i| if i >= base { to_rgb(p.pal[i - base]) } else { let g = (i * 255 / total.max(2)) as u8; [g, g, g] }).collect()
}

fn unpack_file(arm9: Option<&[u8]>, src: &Path, dst: &Path, sel: usize) -> Result<usize, String> {
    let d = fs::read(src).map_err(|e| e.to_string())?;
    let ext = src.extension().and_then(|e| e.to_str()).unwrap_or("").to_lowercase();
    if matches!(ext.as_str(), "bst" | "ima" | "a") {               // several pictures: a folder
        let Some(all) = multi::split(&d) else { return Ok(0); }; let dir = dst.with_extension("");
        for (name, e) in &all { unpack_one(arm9, e, multi::is_bst(&d), &dir.join(format!("{name}.png")), sel).map_err(|e| format!("picture {name}: {e}"))?; }
        return Ok(all.len());
    }
    unpack_one(arm9, &d, false, dst, sel).map(|b| b as usize)
}
fn unpack_one(arm9: Option<&[u8]>, d: &[u8], face: bool, dst: &Path, sel: usize) -> Result<bool, String> {
    if !face && chr::is_chr(d) {
        let c = chr::decode(d)?;
        let (w, h, px) = chr::to_sheet(&c, sel.min(c.pals.len() - 1));
        let pal: Vec<[u8; 3]> = c.pals.iter().flat_map(|p| p.iter().map(|&w| to_rgb(w))).collect();
        if let Some(dir) = dst.parent() { fs::create_dir_all(dir).map_err(|e| e.to_string())?; }
        fs::write(dst, png::write_indexed(w, h, &pal, &px)).map_err(|e| e.to_string())?;
        return Ok(true);
    }
    if !face && (d.len() < 4 || !matches!(&d[..4], b"dIMG" | b"dIMP" | b"dMAP")) { return Ok(false); }
    let p = if face { multi::face(arm9, d)? } else { imp::decode(arm9, d)? };
    let pal = full_rgb(&p);
    if let Some(dir) = dst.parent() { fs::create_dir_all(dir).map_err(|e| e.to_string())?; }
    fs::write(dst, png::write_indexed(p.w, p.h, &pal, &p.px)).map_err(|e| e.to_string())?;
    Ok(true)
}

fn pack_chr(d: &[u8], img: &png::Image, sel: usize) -> Result<(Vec<u8>, String), String> {
    let old = chr::decode(d)?;
    let n = old.pals.len();
    let had = old.tiles.len();
    let (w, h) = chr::sheet_size(had);
    let more = img.w == w && w == 8 * chr::COLS && img.h > h && img.h % 8 == 0;       // rows added below: new tiles
    if (img.w, img.h) != (w, h) && !more {
        return Err(format!("the PNG is {}x{}, this sprite's sheet is {w}x{h} ({had} tiles of 8x8, {} per row): keep the width, new tiles go into whole rows of 8 pixels below", img.w, img.h, w / 8));
    }
    let t = if more { img.h / 8 * chr::COLS } else { had };
    if more && t > 2560 { return Err(format!("{t} tiles: the biggest sprites of the game have about 2560, more is not tried")); }
    if sel >= n { return Err(format!("--palette {sel}: this sprite has {n} palettes (0..{})", n - 1)); }
    let mut new = chr::Chr { pals: old.pals.clone(), tiles: Vec::with_capacity(t) };
    let px: Vec<u8> = match &img.palette {
        Some(ppal) => {
            if let Some(&bad) = img.px.iter().find(|&&i| i as usize >= n * 16) {
                return Err(format!("the PNG uses colour number {bad}, this sprite has {} colours ({n} palettes of 16)", n * 16));
            }
            for (i, c) in ppal.iter().enumerate().take(n * 16) {
                let w = to_555(*c);
                if old.pals[i / 16][i % 16] & 0x7FFF != w { new.pals[i / 16][i % 16] = w; } // unchanged colours keep their stored word
            }
            img.px.iter().map(|&i| i & 15).collect()
        }
        None => {
            // RGB(A): match to palette `sel`; new colours take colour numbers no tile uses
            let (_, _, oldpx) = chr::to_sheet(&old, 0);
            let mut used = [false; 16];
            used[0] = true;
            for tl in &old.tiles { for &v in tl.iter() { used[v as usize] = true; } }
            let mut out = Vec::with_capacity(img.w * img.h);
            for (k, c) in img.px.chunks(4).enumerate() {
                if c[3] < 128 { out.push(0); continue; }
                let w = to_555([c[0], c[1], c[2], 255]);
                let pal = &mut new.pals[sel];
                let o = oldpx.get(k).copied().unwrap_or(0) as usize;
                // a PNG without transparency shows colour 0 in its palette colour: that colour stays transparent
                let idx = if (pal[o] & 0x7FFF) == w { o } else if let Some(i) = (1..16).find(|&i| pal[i] & 0x7FFF == w && used[i]) { i }
                    else if pal[0] & 0x7FFF == w { 0 } else {
                    let free = (1..16).find(|&i| !used[i]).ok_or_else(|| format!(
                        "the PNG has more colours than fit: palette {sel} has 15 colours (+ transparent); save it as a palette PNG"))?;
                    pal[free] = w; used[free] = true; free
                };
                out.push(idx as u8);
            }
            out
        }
    };
    for i in 0..t { new.tiles.push(chr::tile_of(w, &px, i)); }
    let bytes = chr::encode(d, &new);
    let back = chr::decode(&bytes)?;
    if back.tiles != new.tiles || back.pals != new.pals || bytes.len() != d.len() + 32 * (t - had) { return Err("internal error: the packed sprite does not read back the same".into()); }
    let tiles = new.tiles.iter().zip(&old.tiles).filter(|(a, b)| a != b).count();
    let cols: usize = new.pals.iter().zip(&old.pals).map(|(a, b)| a.iter().zip(b).filter(|(x, y)| x != y).count()).sum();
    Ok((bytes, format!("dCHR {t} tiles{}, {n} palettes: {tiles} tiles and {cols} colours changed", if more { format!(" ({} new)", t - had) } else { String::new() })))
}

fn pack(arm9: Option<&[u8]>, orig: &Path, pic: &Path, out: &Path, sel: usize) -> Result<String, String> {
    let d = fs::read(orig).map_err(|e| format!("{}: {e}", orig.display()))?;
    let image = |p: &Path| png::read(&fs::read(p).map_err(|e| format!("{}: {e}", p.display()))?).map_err(|e| format!("{}: {e}", p.display()));
    let (new, msg) = if pic.is_dir() {
        let all = multi::split(&d).ok_or(format!("{} does not hold several pictures: give one PNG, not a folder", orig.display()))?;
        let (mut n, mut e, mut notes) = (0, vec![], vec![]);
        for (name, old) in &all {
            let p = pic.join(format!("{name}.png")); if !p.is_file() { e.push(old.clone()); continue; }
            let (b, m) = pack_one(arm9, old, multi::is_bst(&d), &image(&p)?, sel).map_err(|x| format!("{}: {x}", p.display()))?;
            if b == *old { e.push(b); continue; }        // the same picture: its bytes stay
            n += 1; e.push(b); notes.push(format!("\n  {name}: {m}"));
        }
        for f in fs::read_dir(pic).map_err(|e| e.to_string())?.flatten() { let f = f.file_name().to_string_lossy().to_string(); if f.ends_with(".png") && !all.iter().any(|a| format!("{}.png", a.0) == f) { return Err(format!("{f}: the file has no picture of this name")); } }
        (multi::join(&d, &e)?, format!("{n} of {} pictures changed, {} -> {} bytes{}", all.len(), d.len(), 0, notes.concat()))
    } else if multi::split(&d).is_some() && !d.starts_with(b"dCHR") { return Err(format!("{} holds several pictures: give the folder with the PNGs", orig.display())); }
    else { pack_one(arm9, &d, false, &image(pic)?, sel)? };
    if let Some(dir) = out.parent() { fs::create_dir_all(dir).map_err(|e| e.to_string())?; }
    fs::write(out, &new).map_err(|e| format!("{}: {e}", out.display()))?;
    Ok(msg.replace("-> 0 bytes", &format!("-> {} bytes", new.len())))
}
/// one picture: the new bytes and what changed
fn pack_one(arm9: Option<&[u8]>, d: &[u8], face: bool, img: &png::Image, sel: usize) -> Result<(Vec<u8>, String), String> {
    if !face && chr::is_chr(d) { return pack_chr(d, img, sel); }
    let read = |d: &[u8]| if face { multi::face(arm9, d) } else { imp::decode(arm9, d) };
    let old = read(d)?;
    if (img.w, img.h) != (old.w, old.h) {
        return Err(format!("the PNG is {}x{}, the game's picture is {}x{}: keep the size", img.w, img.h, old.w, old.h));
    }
    let (base, total) = slots(&old);
    let mut pal = old.pal.clone();
    // the full palette as RGB555 words: shared entries are the grey ramp unpack writes, the file's entries follow
    let mut full: Vec<u16> = full_rgb(&old).iter().map(|c| to_555([c[0], c[1], c[2], 255])).collect();
    for (i, &w) in old.pal.iter().enumerate() { full[base + i] = w & 0x7FFF; }
    let px: Vec<u8> = match &img.palette {
        Some(ppal) => {
            if let Some(&bad) = img.px.iter().find(|&&i| i as usize >= total) {
                return Err(format!("the PNG uses colour number {bad}, this picture has only {total} colours"));
            }
            for (i, c) in ppal.iter().enumerate().take(total).skip(base) {
                let w = to_555(*c);
                if old.pal[i - base] & 0x7FFF != w { pal[i - base] = w; } // an unchanged colour keeps its stored word as it was
            }
            img.px.clone()
        }
        None => {
            let mut used = vec![false; total];
            for &i in &old.px { used[i as usize] = true; }
            used[0] = true;
            for u in used.iter_mut().take(base) { *u = true; }  // shared entries cannot take new colours
            let mut out = Vec::with_capacity(old.px.len());
            for (k, c) in img.px.chunks(4).enumerate() {
                if c[3] < 128 { out.push(0); continue; }
                let w = to_555([c[0], c[1], c[2], 255]);
                let o = old.px[k] as usize;
                let idx = if full[o] == w { o } else if let Some(i) = (1..total).find(|&i| full[i] == w && used[i]) { i } else {
                    let free = (base.max(1)..total).find(|&i| !used[i]).ok_or_else(|| format!(
                        "the PNG has more colours than fit: this picture has {} palette entries of its own (save it as a palette PNG)", total - base))?;
                    full[free] = w; pal[free - base] = w; used[free] = true; free
                };
                out.push(idx as u8);
            }
            out
        }
    };
    if face { pal[0] = old.pal[0]; }                              // see-through, not in the file: whatever the PNG has there
    if px == old.px && pal == old.pal { return Ok((d.to_vec(), format!("{} {}x{}: nothing changed", old.kind, old.w, old.h))); }
    let new = if face { multi::new_face(arm9, d, &pal, &px)? } else { imp::encode(arm9, d, &pal, &px)? };
    // check: the new file must decode to exactly these pixels
    let back = read(&new)?;
    if back.px != px || back.pal != pal { return Err("internal error: the packed picture does not read back the same".into()); }
    let changed = px.iter().zip(&old.px).filter(|(a, b)| a != b).count();
    let n = new.len();
    Ok((new, format!("{} {}x{}: {changed} pixels and {} colours changed, {} -> {} bytes", old.kind, old.w, old.h,
               pal.iter().zip(&old.pal).filter(|(a, b)| a != b).count(), d.len(), n)))
}

fn scripts(src: &Path) -> Vec<(String, PathBuf)> {
    let mut v = Vec::new();
    if src.is_file() { v.push((src.file_name().unwrap().to_string_lossy().into_owned(), src.to_path_buf())); return v; }
    let mut stack = vec![src.to_path_buf()];
    while let Some(dir) = stack.pop() {
        for e in fs::read_dir(&dir).unwrap_or_else(|e| die(format!("{}: {e}", dir.display()))).flatten() {
            let p = e.path();
            if p.is_dir() { stack.push(p); }
            else if p.extension().map_or(false, |x| x.eq_ignore_ascii_case("sb")) {
                v.push((p.strip_prefix(src).unwrap().to_string_lossy().replace('\\', "/"), p));
            }
        }
    }
    v.sort();
    v
}

const TEXTS_HEAD: &str = "# Texts of the game's scripts, made by dbzpack. Change the text after \"N = \" and keep the number; lines you do not\n\
# change (or delete) stay as they are. Tags: <p> new text box, <n> new line, <k> wait for a key, <c=#rrggbb> colour, <c> back\n\
# to the normal colour, <w=N> pause, <d> (seen in the game, meaning unknown). The game's letters are Windows-1252 (é, œ, ’ …);\n\
# \\\\ is a backslash, \\xNN a raw byte. A text box holds about 3 lines of ~30 letters. Then: dbzpack texts-pack this.txt <script folder> <mod folder>\n";

fn texts_export(src: &Path, out: &Path) -> Result<String, String> {
    let list = scripts(src);
    if list.is_empty() { return Err(format!("{}: no scripts (.sb) found", src.display())); }
    let mut o = String::from(TEXTS_HEAD);
    o.push_str(&format!("# from: {}\n", src.display()));
    let (mut nf, mut ns) = (0, 0);
    for (rel, p) in &list {
        let d = fs::read(p).map_err(|e| format!("{}: {e}", p.display()))?;
        let t = sbtext::read(&d).map_err(|e| format!("{}: {e}", p.display()))?;
        let lines: Vec<String> = t.strings.iter().enumerate().filter(|(_, s)| !sbtext::is_note(s))
            .map(|(i, s)| format!("{i} = {}\n", sbtext::to_line(s))).collect();
        if lines.is_empty() { continue; }
        o.push_str(&format!("\n[{rel}]\n"));
        ns += lines.len(); nf += 1;
        o.extend(lines);
    }
    fs::write(out, o).map_err(|e| format!("{}: {e}", out.display()))?;
    Ok(format!("{ns} texts of {nf} scripts written to {}", out.display()))
}

fn sprite_file(p: &Path) -> Result<Vec<u8>, String> { let d = fs::read(p).map_err(|e| format!("{}: {e}", p.display()))?; if chr::is_chr(&d) && chr::decode(&d).is_ok() { Ok(d) } else { Err(format!("{} is not a sprite file (.chr)", p.display())) } }
/// out: a .txt gets the animations as text, a folder their pictures
fn frames(src: &Path, out: &Path, sel: usize) -> Result<String, String> {
    let d = sprite_file(src)?; let a = anim::read(&d)?;
    if out.extension().is_some_and(|e| e.eq_ignore_ascii_case("txt")) { fs::write(out, anim::to_text(&a)).map_err(|e| format!("{}: {e}", out.display()))?; return Ok(format!("{} animations written to {}", a.len(), out.display())); }
    let c = chr::decode(&d)?; if sel >= c.pals.len() { return Err(format!("--palette {sel}: this sprite has {} palettes", c.pals.len())); }
    let pal: Vec<[u8; 3]> = c.pals.iter().flat_map(|p| p.iter().map(|&w| to_rgb(w))).collect(); fs::create_dir_all(out).map_err(|e| e.to_string())?; let mut n = 0;
    for (i, f) in a.iter().enumerate() { if let Some((w, h, px)) = anim::draw(&c, f, sel) { fs::write(out.join(format!("{i:02}.png")), png::write_indexed(w, h, &pal, &px)).map_err(|e| e.to_string())?; n += 1; } }
    Ok(format!("{n} animations drawn into {}", out.display()))
}
fn frames_pack(txt: &Path, orig: &Path, out: &Path) -> Result<String, String> {
    let d = sprite_file(orig)?; let old = anim::read(&d)?; let new = anim::from_text(&read_text(txt)?, chr::decode(&d)?.tiles.len()).map_err(|e| format!("{}: {e}", txt.display()))?;
    if new.len() < old.len() { return Err(format!("{}: {} animations, the sprite has {} and the game asks for them by number", txt.display(), new.len(), old.len())); }
    let b = if new == old { d.clone() } else { anim::write(&d, &new)? }; if anim::read(&b)? != new { return Err("internal error: the animations do not read back the same".into()); }
    if let Some(dir) = out.parent() { fs::create_dir_all(dir).map_err(|e| e.to_string())?; } fs::write(out, &b).map_err(|e| format!("{}: {e}", out.display()))?;
    Ok(format!("{} animations, {} of them changed or new, {} -> {} bytes", new.len(), new.iter().enumerate().filter(|(i, f)| old.get(*i) != Some(f)).count(), d.len(), b.len()))
}

/// One .txt per script; every function as "replace NAME:" with its lines, so a changed one can go into a mod as it is.
fn script_list(src: &Path, out: &Path, notes: bool) -> Result<String, String> {
    let list = scripts(src);
    if list.is_empty() { return Err(format!("{}: no scripts (.sb) found", src.display())); }
    let (mut n, mut bad) = (0, 0);
    for (rel, p) in &list {
        let d = fs::read(p).map_err(|e| format!("{}: {e}", p.display()))?;
        let full = p.to_string_lossy().replace('\\', "/"); let path = full.rfind("/script/").map_or(rel.as_str(), |i| &full[i + 1..]);
        let (t, b) = script::list(&d, path, notes).map_err(|e| format!("{}: {e}", p.display()))?;
        let dst = if src.is_dir() { out.join(rel).with_extension("txt") } else if out.is_dir() { out.join(p.file_name().unwrap()).with_extension("txt") } else { out.to_path_buf() };
        if let Some(d) = dst.parent() { fs::create_dir_all(d).map_err(|e| format!("{}: {e}", d.display()))?; }
        fs::write(&dst, format!("# Written by dbzpack from the game's script. In a mod (scripts/<any name>.txt) keep only the line in [ ] and the functions you change.\n{t}")).map_err(|e| format!("{}: {e}", dst.display()))?;
        n += 1; bad += b;
    }
    Ok(format!("{n} scripts written to {}{}", out.display(), if bad > 0 { format!("; {bad} functions are only there as plain instructions") } else { String::new() }))
}

fn texts_pack(txt: &Path, src: &Path, out: &Path) -> Result<String, String> {
    let text = fs::read_to_string(txt).map_err(|e| format!("{}: {e}", txt.display()))?;
    let text = text.strip_prefix('\u{FEFF}').unwrap_or(&text);
    // file -> [(line, number, bytes)]
    let mut files: Vec<(String, Vec<(usize, usize, Vec<u8>)>)> = Vec::new();
    for (ln, line) in text.lines().enumerate() {
        let ln = ln + 1;
        let l = line.trim_end_matches('\r');
        if l.trim().is_empty() || l.starts_with('#') { continue; }
        if l.starts_with('[') && l.trim_end().ends_with(']') { files.push((l.trim_end()[1..l.trim_end().len() - 1].to_string(), Vec::new())); continue; }
        let (num, val) = l.split_once(" = ").or_else(|| l.split_once('=').map(|(a, b)| (a, b.strip_prefix(' ').unwrap_or(b))))
            .ok_or(format!("line {ln}: expected \"number = text\" or [script]"))?;
        let n: usize = num.trim().parse().map_err(|_| format!("line {ln}: \"{}\" is not a number", num.trim()))?;
        let f = files.last_mut().ok_or(format!("line {ln}: a text before the first [script] line"))?;
        f.1.push((ln, n, sbtext::from_line(val).map_err(|e| format!("line {ln}: {e}"))?));
    }
    let (mut nf, mut ns) = (0, 0);
    for (rel, items) in &files {
        let p = if src.is_file() { src.to_path_buf() } else { src.join(rel) };
        let d = fs::read(&p).map_err(|e| format!("[{rel}]: {}: {e}", p.display()))?;
        let t = sbtext::read(&d).map_err(|e| format!("[{rel}]: {e}"))?;
        let mut strings = t.strings.clone();
        let mut changed = 0;
        for (ln, n, v) in items {
            let s = strings.get_mut(*n).ok_or(format!("line {ln}: [{rel}] has only {} texts", t.strings.len()))?;
            if s != v { *s = v.clone(); changed += 1; }
        }
        if changed == 0 { continue; }
        let new = sbtext::write(&d, &t, &strings);
        if sbtext::read(&new).map(|b| b.strings) != Ok(strings) { return Err(format!("internal error: [{rel}] does not read back the same")); }
        let o = if out.extension().map_or(false, |x| x.eq_ignore_ascii_case("sb")) { out.to_path_buf() } else { out.join(rel) };
        if let Some(dir) = o.parent() { fs::create_dir_all(dir).map_err(|e| e.to_string())?; }
        fs::write(&o, new).map_err(|e| format!("{}: {e}", o.display()))?;
        nf += 1; ns += changed;
    }
    Ok(format!("{ns} changed texts in {nf} scripts written to {}", out.display()))
}

/// One string as a table cell: like a text line, but a leading quote is written as \x22 (spreadsheets read "..." as quoted).
fn cell_of(s: &[u8]) -> String {
    let l = sbtext::to_line(s);
    match l.strip_prefix('"') { Some(r) => format!("\\x22{r}"), None => l }
}

fn bdat_export(src: &Path, out: &Path) -> Result<String, String> {
    let d = fs::read(src).map_err(|e| format!("{}: {e}", src.display()))?;
    let tables = bdat::read(&d).map_err(|e| format!("{}: {e}", src.display()))?;
    fs::create_dir_all(out).map_err(|e| format!("{}: {e}", out.display()))?;
    let mut rows = 0;
    for t in &tables {
        let cols: Vec<&bdat::Field> = t.fields.iter().filter(|f| f.kind != bdat::Kind::None).collect();
        let mut o = String::from("row");
        for f in &cols { o.push('\t'); o.push_str(&f.name); }
        o.push('\n');
        for (r, row) in t.rows.iter().enumerate() {
            o.push_str(&r.to_string());
            for v in row {
                o.push('\t');
                match v { bdat::Value::Int(n) => o.push_str(&n.to_string()), bdat::Value::Str(s) => o.push_str(&cell_of(s)) }
            }
            o.push('\n');
        }
        rows += t.rows.len();
        let p = out.join(format!("{}.tsv", t.name));
        fs::write(&p, o).map_err(|e| format!("{}: {e}", p.display()))?;
    }
    Ok(format!("{} tables ({rows} rows) written to {}", tables.len(), out.display()))
}

/// A table file as text: UTF-8 (with or without BOM), else Windows-1252 (as some spreadsheets save "text" files).
fn read_text(p: &Path) -> Result<String, String> {
    let b = fs::read(p).map_err(|e| format!("{}: {e}", p.display()))?;
    match String::from_utf8(b) {
        Ok(s) => Ok(s.strip_prefix('\u{FEFF}').map(String::from).unwrap_or(s)),
        Err(e) => Ok(e.into_bytes().iter().map(|&c| sbtext::cp1252_char(c)).collect()),
    }
}

fn bdat_pack(dir: &Path, orig: &Path, out: &Path) -> Result<String, String> {
    let d = fs::read(orig).map_err(|e| format!("{}: {e}", orig.display()))?;
    let mut tables = bdat::read(&d).map_err(|e| format!("{}: {e}", orig.display()))?;
    let (mut nt, mut cells, mut added) = (0, 0, 0);
    let mut files: Vec<PathBuf> = fs::read_dir(dir).map_err(|e| format!("{}: {e}", dir.display()))?.flatten().map(|e| e.path())
        .filter(|p| p.extension().map_or(false, |x| x.eq_ignore_ascii_case("tsv"))).collect();
    files.sort();
    if files.is_empty() { return Err(format!("{}: no table files (.tsv) found", dir.display())); }
    for p in &files {
        let stem = p.file_stem().unwrap().to_string_lossy().into_owned();
        let fname = p.file_name().unwrap().to_string_lossy().into_owned();
        let t = tables.iter_mut().find(|t| t.name == stem)
            .ok_or(format!("{fname}: the game has no table \"{stem}\" (the file name must be the table's name)"))?;
        let cols: Vec<(String, bdat::Kind)> = t.fields.iter().filter(|f| f.kind != bdat::Kind::None).map(|f| (f.name.clone(), f.kind)).collect();
        let text = read_text(p)?;
        let mut lines = text.lines().enumerate().filter(|(_, l)| !l.trim().is_empty());
        let (_, head) = lines.next().ok_or(format!("{fname}: the file is empty"))?;
        let head: Vec<&str> = head.trim_end_matches('\r').split('\t').map(|h| h.trim()).collect();
        if head.first() != Some(&"row") { return Err(format!("{fname}: the first line must be the column names, starting with \"row\"")); }
        let mut map = Vec::new(); // column of the file -> field index
        for h in head.iter().skip(1) {
            if h.is_empty() { map.push(None); continue; }
            let i = cols.iter().position(|(n, _)| n == h).ok_or(format!("{fname}: the table has no column \"{h}\""))?;
            if map.contains(&Some(i)) { return Err(format!("{fname}: the column \"{h}\" is there twice")); }
            map.push(Some(i));
        }
        let before = t.rows.len();
        let mut changed = 0;
        for (ln, line) in lines {
            let ln = ln + 1;
            let cells_in: Vec<&str> = line.trim_end_matches('\r').split('\t').collect();
            let r: usize = cells_in[0].trim().parse().map_err(|_| format!("{fname} line {ln}: \"{}\" is not a row number", cells_in[0].trim()))?;
            if r > t.rows.len() { return Err(format!("{fname} line {ln}: row {r} leaves a gap (the table has {} rows; new rows go right after the last)", t.rows.len())); }
            if r == t.rows.len() { let last = t.rows.last().cloned().ok_or(format!("{fname}: the table has no rows to copy"))?; t.rows.push(last); }
            for (c, cell) in cells_in.iter().enumerate().skip(1) {
                let Some(Some(i)) = map.get(c - 1) else {
                    if cell.trim().is_empty() { continue; }
                    return Err(format!("{fname} line {ln}: more cells than column names"));
                };
                let (name, kind) = &cols[*i];
                let mut cell = *cell;
                let unq;
                if cell.len() >= 2 && cell.starts_with('"') && cell.ends_with('"') { unq = cell[1..cell.len() - 1].replace("\"\"", "\""); cell = &unq; }
                let v = if *kind == bdat::Kind::Str {
                    bdat::Value::Str(sbtext::from_line(cell).map_err(|e| format!("{fname} line {ln}, {name}: {e}"))?)
                } else {
                    let n: i64 = cell.trim().parse().map_err(|_| format!("{fname} line {ln}, {name}: \"{}\" is not a whole number", cell.trim()))?;
                    let (lo, hi) = kind.range();
                    if n < lo || n > hi { return Err(format!("{fname} line {ln}, {name}: {n} is outside {lo}..{hi}")); }
                    bdat::Value::Int(n)
                };
                if t.rows[r][*i] != v { t.rows[r][*i] = v; changed += 1; }
            }
        }
        if changed > 0 || t.rows.len() != before { nt += 1; }
        cells += changed; added += t.rows.len() - before;
    }
    let new = bdat::write(&tables)?;
    if new.len() > bdat::MAX_SIZE {
        return Err(format!("the new file is {} bytes, the game has room for {} (shorten texts or remove added rows)", new.len(), bdat::MAX_SIZE));
    }
    // check: the new file reads back to the same tables
    let back = bdat::read(&new).map_err(|e| format!("internal error: {e}"))?;
    if back.len() != tables.len() || back.iter().zip(&tables).any(|(a, b)| a.rows != b.rows) { return Err("internal error: the new file does not read back the same".into()); }
    if let Some(p) = out.parent() { if !p.as_os_str().is_empty() { fs::create_dir_all(p).map_err(|e| e.to_string())?; } }
    fs::write(out, &new).map_err(|e| format!("{}: {e}", out.display()))?;
    Ok(format!("{cells} changed values{} in {nt} tables, {} -> {} bytes, written to {}",
               if added > 0 { format!(" and {added} new rows") } else { String::new() }, d.len(), new.len(), out.display()))
}

fn main() {
    let mut args: Vec<String> = env::args().skip(1).collect();
    let mut arm9_path = None;
    if let Some(i) = args.iter().position(|a| a == "--arm9") {
        if i + 1 >= args.len() { die("--arm9 needs a file"); }
        arm9_path = Some(PathBuf::from(args.remove(i + 1))); args.remove(i);
    }
    let mut sel = 0usize;
    if let Some(i) = args.iter().position(|a| a == "--palette") {
        if i + 1 >= args.len() { die("--palette needs a number"); }
        sel = args.remove(i + 1).parse().unwrap_or_else(|_| die("--palette needs a number (0 = first palette)")); args.remove(i);
    }
    if args.is_empty() || matches!(args[0].as_str(), "-h" | "--help" | "help") { println!("{USAGE}"); return; }
    let a: Vec<&str> = args.iter().map(|s| s.as_str()).collect();
    match a.as_slice() {
        ["unpack", src, out] => {
            let src = Path::new(src);
            let arm9 = find_arm9(arm9_path, src);
            let (mut n, mut fail) = (0, 0);
            if src.is_file() {
                let dst = Path::new(out).join(src.file_name().unwrap()).with_extension(format!("{}.png", src.extension().and_then(|e| e.to_str()).unwrap_or("")));
                match unpack_file(arm9.as_deref(), src, &dst, sel) {
                    Ok(k) if k > 0 => n += k,
                    Ok(_) => die(format!("{}: not a picture of the game", src.display())),
                    Err(e) => die(format!("{}: {e}", src.display())),
                }
            } else {
                let mut stack = vec![src.to_path_buf()];
                while let Some(dir) = stack.pop() {
                    let rd = fs::read_dir(&dir).unwrap_or_else(|e| die(format!("{}: {e}", dir.display())));
                    for e in rd.flatten() {
                        let p = e.path();
                        if p.is_dir() { stack.push(p); continue; }
                        let rel = p.strip_prefix(src).unwrap();
                        let dst = Path::new(out).join(rel).with_extension(format!("{}.png", p.extension().and_then(|e| e.to_str()).unwrap_or("")));
                        match unpack_file(arm9.as_deref(), &p, &dst, sel) {
                            Ok(k) => n += k,
                            Err(e) => { eprintln!("{}: {e}", p.display()); fail += 1; }
                        }
                    }
                }
            }
            println!("{n} pictures written to {out}{}", if fail > 0 { format!(", {fail} failed") } else { String::new() });
            if fail > 0 { exit(1); }
        }
        ["pack", orig, pic, out] => {
            let arm9 = find_arm9(arm9_path, Path::new(orig));
            match pack(arm9.as_deref(), Path::new(orig), Path::new(pic), Path::new(out), sel) {
                Ok(msg) => println!("{out}: {msg}"),
                Err(e) => die(e),
            }
        }
        ["edit", rest @ ..] => {
            let browser = !rest.contains(&"--no-browser"); let folder = rest.iter().find(|a| !a.starts_with("--")).map(PathBuf::from);
            if let Err(e) = edit::run(folder, browser) { die(e); }
        }
        ["frames", src, out] => match frames(Path::new(src), Path::new(out), sel) { Ok(m) => println!("{m}"), Err(e) => die(e) },
        ["frames-pack", txt, orig, out] => match frames_pack(Path::new(txt), Path::new(orig), Path::new(out)) { Ok(m) => println!("{m}"), Err(e) => die(e) },
        ["script", src, out] => match script_list(Path::new(src), Path::new(out), false) { Ok(m) => println!("{m}"), Err(e) => die(e) },
        ["script", src, out, "--notes"] => match script_list(Path::new(src), Path::new(out), true) { Ok(m) => println!("{m}"), Err(e) => die(e) },
        ["texts", src, out] => match texts_export(Path::new(src), Path::new(out)) { Ok(m) => println!("{m}"), Err(e) => die(e) },
        ["bdat", src, out] => match bdat_export(Path::new(src), Path::new(out)) { Ok(m) => println!("{m}"), Err(e) => die(e) },
        ["bdat-pack", dir, orig, out] => match bdat_pack(Path::new(dir), Path::new(orig), Path::new(out)) { Ok(m) => println!("{m}"), Err(e) => die(e) },
        ["texts-pack", txt, src, out] => match texts_pack(Path::new(txt), Path::new(src), Path::new(out)) { Ok(m) => println!("{m}"), Err(e) => die(e) },
        ["info", f] => {
            let d = fs::read(f).unwrap_or_else(|e| die(format!("{f}: {e}")));
            if chr::is_chr(&d) {
                let c = chr::decode(&d).unwrap_or_else(|e| die(format!("{f}: {e}")));
                let (w, h) = chr::sheet_size(c.tiles.len());
                println!("{f}: dCHR sprite, {} tiles (sheet {w}x{h}), {} palettes of 16 colours, {} bytes ({} of animation data)",
                         c.tiles.len(), c.pals.len(), d.len(), d.len() - 8 - 32 * c.pals.len() - 32 * c.tiles.len());
                return;
            }
            let arm9 = find_arm9(arm9_path, Path::new(f));
            match imp::decode(arm9.as_deref(), &d) {
                Ok(p) => {
                    let (base, total) = slots(&p);
                    let mut used = vec![false; total];
                    for &i in &p.px { used[i as usize] = true; }
                    let own = used[base..].iter().filter(|&&u| u).count();
                    let shared = if base > 0 { format!(" (entries {base}..{}; {} shared colours below)", total - 1, used[..base].iter().filter(|&&u| u).count()) } else { String::new() };
                    println!("{f}: {} {}x{}, {} colours of its own, {own} used{shared}, {} bytes", p.kind, p.w, p.h, p.pal.len(), d.len());
                }
                Err(e) => die(format!("{f}: {e}")),
            }
        }
        _ => { eprintln!("{USAGE}"); exit(2); }
    }
}
