//! The game's scripts (`.sb`) as text, in the language the game reads from a mod's `scripts` folder (docs/MODS.md, src/core/modscript.c).
//! The bytecode is a stack machine with big-endian numbers; everything else in the file is little-endian. A function that does not
//! fit the language is written as a remark with its plain instructions.
use crate::sbtext::to_line;
use std::collections::{BTreeMap, BTreeSet, HashMap};

fn w32(d: &[u8], o: usize) -> Result<usize, String> { Ok(u32::from_le_bytes(d.get(o..o + 4).ok_or("script is cut short")?.try_into().unwrap()) as usize) }
fn text_at(d: &[u8], o: usize) -> Result<Vec<u8>, String> {
    let r = d.get(o..).ok_or("script is damaged")?; Ok(r[..r.iter().position(|&b| b == 0).ok_or("script is damaged")?].to_vec())
}

#[derive(Clone, Debug)]
enum Arg { None, Num(i64), Switch(usize, Vec<(i64, usize)>) }
struct Op { code: u8, arg: Arg, len: usize }

struct Script { ops: BTreeMap<usize, Op>, size: usize, globals: Vec<i32>, texts: Vec<Vec<u8>>, labels: Vec<(String, usize)>, imports: Vec<String> }

fn operand(o: u8) -> Result<usize, String> {
    Ok(match o {
        0x13 => 4,
        0x14 | 0x21 | 0x23 | 0x26 | 0x28 | 0x2E..=0x32 | 0x38..=0x3C | 0x46 | 0x4A => 1,
        0x15 | 0x20 | 0x22 | 0x25 | 0x27 | 0x29..=0x2D | 0x33..=0x37 | 0x41..=0x43 | 0x45 | 0x49 => 2,
        0..=0x61 => 0,
        _ => return Err(format!("unknown instruction {o:#04x}")),
    })
}

fn read(d: &[u8]) -> Result<Script, String> {
    if d.len() < 0x40 || &d[..4] != b"SB  " { return Err("not a script of the game (no SB header)".into()); }
    let sec = |k: usize| -> Result<(usize, usize), String> { let o = w32(d, 8 + 4 * k)?; if o == 0 { return Ok((0, 0)); } let r = (o + w32(d, o)?, w32(d, o + 4)?); if r.1 > d.len() { return Err("script is damaged".into()); } Ok(r) };
    let name = |o: usize| -> Result<String, String> { Ok(String::from_utf8_lossy(&text_at(d, o)?).into_owned()) };
    let code = sec(0)?.0; let size = w32(d, w32(d, 8)? + 8)?;
    let c = d.get(code..code.checked_add(size).ok_or("script is damaged")?).ok_or("script is damaged")?;
    let (a, n) = sec(1)?; let globals = (0..n).map(|i| Ok(w32(d, a + 4 * i)? as u32 as i32)).collect::<Result<_, String>>()?;
    let (a, n) = sec(2)?; let texts = (0..n).map(|i| text_at(d, a + 4 * n + w32(d, a + 4 * i)?)).collect::<Result<_, _>>()?;
    let (a, n) = sec(3)?; let labels = (0..n).map(|i| Ok((name(a + w32(d, a + 8 * i)?)?, w32(d, a + 8 * i + 4)?))).collect::<Result<_, String>>()?;
    let (a, n) = sec(4)?; let imports = (0..n).map(|i| { let w = w32(d, a + 4 * i)?; Ok(format!("{}.{}", name(a + 4 * n + (w >> 16))?, name(a + 4 * n + (w & 0xFFFF))?)) }).collect::<Result<_, String>>()?;
    let be = |at: usize, n: usize, signed: bool| -> Result<i64, String> {
        let v = c.get(at..at + n).ok_or("the code is cut short")?.iter().fold(0i64, |v, &b| v << 8 | b as i64);
        Ok(if signed && n > 0 && v >> (8 * n - 1) != 0 { v - (1 << (8 * n)) } else { v })
    };
    let mut ops = BTreeMap::new(); let mut pc = 0;
    while pc < size {
        let o = c[pc];
        let (arg, len) = if o == 0x62 {
            let k = be(pc + 1, 1, false)? as usize; let to = |at| Ok::<usize, String>((pc as i64 + be(at, 4, true)?) as usize);
            (Arg::Switch(to(pc + 2)?, (0..k).map(|i| Ok((be(pc + 6 + 8 * i, 4, true)?, to(pc + 10 + 8 * i)?))).collect::<Result<_, String>>()?), 6 + 8 * k)
        } else {
            let n = operand(o)?; let v = be(pc + 1, n, matches!(o, 0x13..=0x15 | 0x41..=0x43))?;
            (if n == 0 { Arg::None } else if matches!(o, 0x41..=0x43) { Arg::Num(v + pc as i64) } else { Arg::Num(v) }, 1 + n)
        };
        ops.insert(pc, Op { code: o, arg, len }); pc += len;
    }
    Ok(Script { ops, size, globals, texts, labels, imports })
}

const SIGN: [(&str, u8); 17] = [("+", 8), ("-", 8), ("*", 9), ("/", 9), ("%", 9), ("|", 3), ("&", 4), (">>", 7), ("<<", 7), ("==", 5), (">", 6), ("<", 6), (">=", 6), ("<=", 6), ("!=", 5), ("||", 1), ("&&", 2)];
const KIND: [&str; 5] = ["", ":text", ":t3", ":label", ":t5"];

/// A value on the stack as text: how tightly it holds together, and what an instruction may need to know about it.
#[derive(Clone)]
struct Val { t: String, lvl: u8, num: Option<i64>, frame: bool, table: Option<(i64, String)> }
fn val(t: String) -> Val { Val { t, lvl: 10, num: None, frame: false, table: None } }
struct Line { ind: usize, at: Option<usize>, t: String }

struct Lister<'a> { s: &'a Script, goto: BTreeSet<usize>, notes: bool }
type Out = Result<Vec<Line>, String>;

impl Lister<'_> {
    fn index(&self, v: &Val) -> String {
        if let Some(n) = v.num.filter(|n| *n >= 0) { return format!("g{n}"); }
        if let Some((g, x)) = &v.table { return format!("g{g}[{x}]"); }
        format!("g[{}]", v.t)
    }
    fn label(&self, n: i64) -> Result<&str, String> { Ok(&self.s.labels.get(n as usize).ok_or("no such label")?.0) }
    fn before(&self, v: usize, from: usize) -> Option<(usize, &Op)> { self.s.ops.range(from..v).next_back().map(|(p, o)| (*p, o)) }

    /// brk / cont: where "break" and "continue" lead here
    fn block(&mut self, a: usize, end: usize, ind: usize, brk: Option<usize>, cont: Option<usize>) -> Out {
        let s = self.s; let mut out: Vec<Line> = vec![]; let mut st: Vec<Val> = vec![]; let mut pc = a; let mut first = a;
        let few = || "empty stack".to_string();
        while pc < end {
            if st.is_empty() { first = pc; }
            let op = s.ops.get(&pc).ok_or("not at an instruction")?; let mut nxt = pc + op.len; let o = op.code;
            let n = if let Arg::Num(n) = op.arg { n } else { 0 };
            let mut stmt: Option<String> = None;
            match o {
                0x00 => return Err("nop".into()),
                0x01 => { let v = st.pop().ok_or_else(few)?; st.push(val(format!("-({})", v.t))); }
                0x02..=0x12 => {
                    let (y, x) = (st.pop().ok_or_else(few)?, st.pop().ok_or_else(few)?); let (sign, l) = SIGN[o as usize - 2]; if x.frame || y.frame { return Err("frame in a sum".into()); }
                    let p = |v: &Val, min: u8| if v.lvl < min { format!("({})", v.t) } else { v.t.clone() };
                    let mut r = val(format!("{} {sign} {}", p(&x, l), p(&y, l + 1))); r.lvl = l;
                    if let (2, Some(g), Some(_)) = (o, x.num, &x.table) { r.table = Some((g, y.t.clone())); }
                    st.push(r);
                }
                0x13..=0x21 => {
                    let v = match o { 0x16 => -1, 0x17..=0x1F => o as i64 - 0x17, _ => n }; let mut r = val(v.to_string()); r.num = Some(v);
                    if o == 0x20 { r.table = Some((v, String::new())); }                     // written with 2 bytes: the start of a table
                    st.push(r);
                }
                0x22 | 0x23 => { let l = self.label(n)?.to_string(); st.push(val(format!("&{l}"))); }
                0x24 => st.push(val("none".into())),
                0x25..=0x28 => { let t = s.texts.get(n as usize).ok_or("no such text")?; st.push(val(format!("\"{}\"{}", to_line(t).replace('"', "\\\""), if o > 0x26 { ":t3" } else { "" }))); }
                0x29..=0x32 => st.push(val(format!("g{n}{}", KIND[(o as usize - 0x29) % 5]))),
                0x33..=0x3C => st.push(val(format!("arg{n}{}", KIND[(o as usize - 0x33) % 5]))),
                0x4F..=0x53 => { let v = st.pop().ok_or_else(few)?; let mut i = self.index(&v); if v.num.is_some() { i = format!("g[{}]", v.t); } st.push(val(format!("{i}{}", KIND[o as usize - 0x4F]))); }
                0x44 => { let mut v = val(String::new()); v.frame = true; st.push(v); }
                0x45 | 0x46 => {
                    let k = st.iter().rposition(|v| v.frame).ok_or("call without a frame")?; let v: Vec<_> = st.drain(k..).skip(1).map(|v| v.t).collect();
                    stmt = Some(format!("{}({})", self.label(n)?, v.join(", ")));
                }
                0x49 | 0x4A => {
                    let k = st.pop().and_then(|v| v.num).ok_or("number of arguments")? as usize; if k > st.len() { return Err(few()); }
                    let v: Vec<_> = st.drain(st.len() - k..).collect(); if v.iter().any(|v| v.frame) { return Err("frame in a call".into()); }
                    let name = s.imports.get(n as usize).ok_or("no such function")?; let t = format!("{name}({})", v.into_iter().map(|v| v.t).collect::<Vec<_>>().join(", "));
                    if nxt < end && s.ops[&nxt].code == 0x4B { nxt += 1; st.push(val(t)); }
                    else if name == "deb.put" && !self.notes && st.is_empty() { out.push(Line { ind, at: Some(first), t: String::new() }); }      // the developers' notes: do nothing in the game
                    else { stmt = Some(t); }
                }
                0x3D => { let i = st.pop().ok_or_else(few)?; let v = st.pop().ok_or_else(few)?; stmt = Some(format!("{} = {}", self.index(&i), v.t)); }
                0x5E | 0x60 => { let i = st.pop().ok_or_else(few)?; stmt = Some(format!("{} {}= 1", self.index(&i), if o == 0x5E { '+' } else { '-' })); }
                0x5B | 0x4C | 0x4D => { let v = st.pop().ok_or_else(few)?; stmt = Some(format!("{} {}", match o { 0x5B => "wait", 0x4C => "start", _ => "stop" }, v.t)); }
                0x47 => stmt = Some("return".into()),
                0x48 => { let v = st.pop().ok_or_else(few)?; stmt = Some(format!("return {}", v.t)); }
                0x59 => stmt = Some("end".into()),
                0x43 => { let c = st.pop().ok_or_else(few)?; self.goto.insert(n as usize); stmt = Some(format!("if {} goto @{n}@", c.t)); }
                0x42 => {
                    let c = st.pop().ok_or_else(few)?; let v = n as usize; if !st.is_empty() { return Err("a jump inside a value".into()); }
                    if v < nxt || v > end { self.goto.insert(v); out.push(Line { ind, at: Some(first), t: format!("if not ({}) goto @{v}@", c.t) }); pc = nxt; continue; }
                    let last = self.before(v, nxt).filter(|(_, o)| o.code == 0x41).map(|(p, o)| (p, if let Arg::Num(n) = o.arg { n as usize } else { 0 }));
                    let push = |out: &mut Vec<Line>, b: Vec<Line>| if b.iter().any(|l| !l.t.is_empty()) { out.extend(b) } else { out.extend(b); out.push(Line { ind: ind + 1, at: None, t: "nothing".into() }) };
                    match last {
                        Some((j, to)) if to == first => { out.push(Line { ind, at: Some(first), t: format!("while {}:", c.t) }); let b = self.block(nxt, j, ind + 1, Some(v), Some(first))?; push(&mut out, b); pc = v; }
                        Some((j, to)) if to > v && to <= end && Some(to) != brk && s.ops.get(&to).map_or(true, |o| o.code != 0x62) => {
                            out.push(Line { ind, at: Some(first), t: format!("if {}:", c.t) }); let b = self.block(nxt, j, ind + 1, brk, cont)?; push(&mut out, b);
                            let mut b = self.block(v, to, ind + 1, brk, cont)?; let top: Vec<_> = b.iter().filter(|l| l.ind == ind + 1).map(|l| l.t.as_str()).collect();
                            if top.first().is_some_and(|t| t.starts_with("if ") && t.ends_with(':')) && top[1..].iter().all(|t| t.starts_with("elif ") || *t == "else:") {      // else + one if = elif
                                for l in &mut b { l.ind -= 1; } b[0].t.insert_str(0, "el"); out.extend(b);
                            } else { out.push(Line { ind, at: None, t: "else:".into() }); push(&mut out, b); }
                            pc = to;
                        }
                        _ => { out.push(Line { ind, at: Some(first), t: format!("if {}:", c.t) }); let b = self.block(nxt, v, ind + 1, brk, cont)?; push(&mut out, b); pc = v; }
                    }
                    continue;
                }
                0x41 => {
                    let v = n as usize;
                    if let (Some(Op { code: 0x62, arg: Arg::Switch(dflt, cases), len }), 1) = (s.ops.get(&v), st.len()) {
                        let e = v + len; if v < nxt || e > end { return Err("switch".into()); }
                        out.push(Line { ind, at: Some(first), t: format!("switch {}:", st.pop().unwrap().t) });
                        let mut starts: BTreeSet<usize> = cases.iter().map(|c| c.1).collect(); starts.insert(*dflt); let none: Vec<_> = cases.iter().filter(|c| c.1 == e).map(|c| c.0.to_string()).collect(); starts.remove(&e);
                        let starts: Vec<_> = starts.into_iter().collect(); if starts.first().is_some_and(|&t| t != nxt) || starts.last().is_some_and(|&t| t >= v) || (starts.is_empty() && nxt != v) { return Err("switch".into()); }
                        for (i, &t) in starts.iter().enumerate() {
                            let mut l: Vec<_> = cases.iter().filter(|c| c.1 == t).map(|c| c.0.to_string()).collect(); if t == *dflt { l.push("else".into()); }
                            out.push(Line { ind: ind + 1, at: None, t: format!("case {}:", l.join(", ")) });
                            let b = self.block(t, starts.get(i + 1).copied().unwrap_or(v), ind + 2, Some(e), cont)?; let none = b.iter().all(|l| l.t.is_empty()); out.extend(b); if none { out.push(Line { ind: ind + 2, at: None, t: "nothing".into() }); }
                        }
                        if !none.is_empty() || starts.is_empty() { out.push(Line { ind: ind + 1, at: None, t: format!("case {}: nothing", if none.is_empty() { "else".into() } else { none.join(", ") }) }); }
                        pc = e; continue;
                    }
                    stmt = Some(if Some(v) == brk { "break".into() } else if Some(v) == cont { "continue".into() } else { self.goto.insert(v); format!("goto @{v}@") });
                }
                _ => return Err(format!("instruction {o:#04x}")),
            }
            if let Some(t) = stmt { if !st.is_empty() { return Err("values left on the stack".into()); } out.push(Line { ind, at: Some(first), t }); }
            pc = nxt;
        }
        if !st.is_empty() || pc != end { return Err("values left at the end".into()); }
        Ok(out)
    }

    fn function(&mut self, a: usize, b: usize) -> Result<String, String> {
        self.goto.clear(); let lines = self.block(a, b, 1, None, None)?; let mut names = HashMap::new(); let mut o = String::new(); let mut left = self.goto.clone();
        for (i, t) in self.goto.iter().enumerate() { names.insert(*t, format!("L{}", i + 1)); }
        let named = |t: &str| { let mut p = t.rsplitn(3, '@'); match (p.next(), p.next(), p.next()) { (Some(""), Some(n), Some(h)) if h.ends_with("goto ") => format!("{h}{}", names[&n.parse::<usize>().unwrap()]), _ => t.to_string() } };
        for l in &lines {
            if let Some(at) = l.at { if left.remove(&at) { o += &format!("{}{}:\n", "    ".repeat(l.ind), names[&at]); } }
            if !l.t.is_empty() { o += &format!("{}{}\n", "    ".repeat(l.ind), named(&l.t)); }
        }
        if left.remove(&b) { o += &format!("    {}:\n", names[&b]); }
        if !left.is_empty() { return Err("a jump to a place that is no line".into()); }
        if o.is_empty() { o = "    nothing\n".into(); }
        Ok(o)
    }
}

/// The whole script. path: as in the game ("script/EN/..."), notes: with the developers' notes. Returns the text and how many functions it could not write.
pub fn list(d: &[u8], path: &str, notes: bool) -> Result<(String, usize), String> {
    let s = read(d)?; let mut o = format!("[{path}]\n"); let mut bad = 0;
    let set: Vec<_> = s.globals.iter().enumerate().filter(|g| *g.1 != 0).map(|(i, v)| format!("g{i} = {v}")).collect();
    if !s.globals.is_empty() { o += &format!("# variables g0 to g{}", s.globals.len() - 1); if !set.is_empty() { o += "; at the start:"; for c in set.chunks(12) { o += &format!("\n#   {}", c.join(", ")); } } o.push('\n'); }
    let mut at: BTreeMap<usize, Vec<&str>> = BTreeMap::new(); for (n, p) in &s.labels { at.entry(*p).or_default().push(n); }
    let places: Vec<_> = at.keys().copied().chain([s.size]).collect(); let mut l = Lister { s: &s, goto: BTreeSet::new(), notes };
    for w in places.windows(2) {
        let names = &at[&w[0]]; o.push('\n'); if names.len() > 1 { o += &format!("# the same function: {}\n", names[1..].join(", ")); }
        match l.function(w[0], w[1]) {
            Ok(t) => o += &format!("replace {}:\n{t}", names[0]),
            Err(e) => {
                bad += 1; o += &format!("# {}: cannot be written in this language ({e}); its instructions:\n", names[0]);
                for (p, op) in s.ops.range(w[0]..w[1]) { o += &format!("#   {p:04x}: {:02x} {}\n", op.code, match &op.arg { Arg::None => String::new(), Arg::Num(n) => n.to_string(), a => format!("{a:?}") }); }
            }
        }
    }
    Ok((o, bad))
}
