//! dbzpack: turns the game's pictures (dIMG / dIMP / dMAP) into PNG files and edited PNG files back into the game's format,
//! for mods (docs/MODS.md). Works on files you extracted from your own ROM; it never reads or writes the ROM itself.
mod imp;
mod png;

use std::{env, fs, path::{Path, PathBuf}, process::exit};

const USAGE: &str = "dbzpack - pictures of the game to PNG and back (for mods)

  dbzpack unpack <game file or folder> <out folder>   every dIMG / dIMP / dMAP picture to a PNG (folders keep their layout)
  dbzpack pack <original game file> <picture.png> <new file>
                                                      the PNG back into the game's format (same size as the original)
  dbzpack info <game file>                            kind, size and colours of a picture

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
    let total = if p.kind == "dIMG" && p.pal.len() == 16 { 16 } else { 256 };
    (total - p.pal.len(), total)
}
/// The full palette of a picture as RGB; shared entries (not in the file) are a grey ramp.
fn full_rgb(p: &imp::Pic) -> Vec<[u8; 3]> {
    let (base, total) = slots(p);
    (0..total).map(|i| if i >= base { to_rgb(p.pal[i - base]) } else { let g = (i * 255 / total.max(2)) as u8; [g, g, g] }).collect()
}

fn unpack_file(arm9: Option<&[u8]>, src: &Path, dst: &Path) -> Result<bool, String> {
    let d = fs::read(src).map_err(|e| e.to_string())?;
    if d.len() < 4 || !matches!(&d[..4], b"dIMG" | b"dIMP" | b"dMAP") { return Ok(false); }
    let p = imp::decode(arm9, &d)?;
    let pal = full_rgb(&p);
    if let Some(dir) = dst.parent() { fs::create_dir_all(dir).map_err(|e| e.to_string())?; }
    fs::write(dst, png::write_indexed(p.w, p.h, &pal, &p.px)).map_err(|e| e.to_string())?;
    Ok(true)
}

fn pack(arm9: Option<&[u8]>, orig: &Path, pic: &Path, out: &Path) -> Result<String, String> {
    let d = fs::read(orig).map_err(|e| format!("{}: {e}", orig.display()))?;
    let old = imp::decode(arm9, &d)?;
    let img = png::read(&fs::read(pic).map_err(|e| format!("{}: {e}", pic.display()))?)?;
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
    let new = imp::encode(arm9, &d, &pal, &px)?;
    // check: the new file must decode to exactly these pixels
    let back = imp::decode(arm9, &new)?;
    if back.px != px || back.pal != pal { return Err("internal error: the packed picture does not read back the same".into()); }
    if let Some(dir) = out.parent() { fs::create_dir_all(dir).map_err(|e| e.to_string())?; }
    fs::write(out, &new).map_err(|e| format!("{}: {e}", out.display()))?;
    let changed = px.iter().zip(&old.px).filter(|(a, b)| a != b).count();
    Ok(format!("{} {}x{}: {changed} pixels and {} colours changed, {} -> {} bytes", old.kind, old.w, old.h,
               pal.iter().zip(&old.pal).filter(|(a, b)| a != b).count(), d.len(), new.len()))
}

fn main() {
    let mut args: Vec<String> = env::args().skip(1).collect();
    let mut arm9_path = None;
    if let Some(i) = args.iter().position(|a| a == "--arm9") {
        if i + 1 >= args.len() { die("--arm9 needs a file"); }
        arm9_path = Some(PathBuf::from(args.remove(i + 1))); args.remove(i);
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
                match unpack_file(arm9.as_deref(), src, &dst) {
                    Ok(true) => n += 1,
                    Ok(false) => die(format!("{}: not a picture of the game", src.display())),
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
                        match unpack_file(arm9.as_deref(), &p, &dst) {
                            Ok(true) => n += 1,
                            Ok(false) => {}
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
            match pack(arm9.as_deref(), Path::new(orig), Path::new(pic), Path::new(out)) {
                Ok(msg) => println!("{out}: {msg}"),
                Err(e) => die(e),
            }
        }
        ["info", f] => {
            let d = fs::read(f).unwrap_or_else(|e| die(format!("{f}: {e}")));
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
