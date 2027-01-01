//! armlift: lifts the ARM9 static image to C, one function per basic block.
//! usage: armlift <arm9.bin> <outdir>      generate C into outdir (build/gen)
//!        armlift --one <hexword> [hexaddr]  print the C for a single instruction
mod lift;
use std::{collections::{BTreeMap, BTreeSet}, fmt::Write as _, fs, process::exit};

use std::sync::OnceLock;
/// One CPU's code layout: regions are (runtime base address, size, offset in the binary).
struct Cfg { name: &'static str, regions: Vec<(u32, u32, u32)>, roots: Vec<u32>, loose_limit: u32 }
static CFG: OnceLock<Cfg> = OnceLock::new();
fn cfg() -> &'static Cfg { CFG.get().unwrap() }
fn region(a: u32) -> Option<(u32, u32, u32)> { cfg().regions.iter().copied().find(|&(b, s, _)| a >= b && a < b + s) }
fn arm9_cfg(d: &[u8]) -> Cfg {
    // static image + the ITCM autoload block, both read from the module parameters at the end of the binary (the EU and USA builds differ in size);
    // docs/ANALYSIS.md. `loose_limit` is where the code ends and data begins (found by comparing the two builds).
    let magic = d.windows(4).position(|w| w == [0x21, 0x06, 0xC0, 0xDE]).expect("no NitroSDK module parameters in the ARM9 binary");
    let rd = |o: usize| u32::from_le_bytes(d[o..o + 4].try_into().unwrap());
    let p = magic - 0x1C;
    let (list, auto_start) = (rd(p) - 0x0200_0000, rd(p + 8));
    let stat = auto_start - 0x0200_0000;
    let (itcm_addr, itcm_size) = (rd(list as usize), rd(list as usize + 4));
    let loose = match stat { 0x9F7A0 => 0x0209_3000, 0x9F8E0 => 0x0209_2FDC, _ => { eprintln!("unknown ARM9 build (static size {stat:#x}): only the EU and USA releases are known"); exit(1) } };
    Cfg { name: "arm9", regions: vec![(0x0200_0000, stat, 0), (itcm_addr, itcm_size, stat)], roots: vec![0x0200_0800], loose_limit: loose }
}
fn arm7_cfg() -> Cfg {
    // crt0 in main RAM, then two autoloaded blocks: code in ARM7 WRAM and a block at the top of main RAM
    Cfg { name: "arm7", regions: vec![(0x0238_0000, 0x21C, 0), (0x037F_8000, 0xF678, 0x21C), (0x027E_0000, 0x17878, 0xF894)], roots: vec![0x0238_0000, 0x037F_8000], loose_limit: 0x0380_7700 }
}
const BLOCKS_PER_FILE: usize = 1500;

/// hooks.txt: where functions of our own are called, address -> name. A pattern that does not fit exactly once stops the build: the game would lack a function.
fn named_hooks(d: &[u8]) -> BTreeMap<u32, String> {
    let mut found = BTreeMap::new();
    for l in include_str!("../hooks.txt").lines().filter(|l| !l.starts_with('#') && !l.trim().is_empty()) {
        let w: Vec<&str> = l.split_whitespace().collect();
        let at: usize = w[1].parse().expect("hooks.txt: number expected");
        let pat: Vec<(u32, u32)> = w[2..].iter().map(|p| {
            assert!(p.len() == 8, "hooks.txt: {p} is not an instruction word");
            let mask = p.chars().fold(0, |m, c| m << 4 | if c == '?' { 0 } else { 15 });
            (u32::from_str_radix(&p.replace('?', "0"), 16).expect("hooks.txt: hex digits expected"), mask)
        }).collect();
        let hits: Vec<usize> = (0..d.len().saturating_sub(4 * pat.len() - 1)).step_by(4).filter(|&o| pat.iter().enumerate().all(|(k, &(v, m))| word_at(d, o + 4 * k) & m == v)).collect();
        if hits.len() != 1 { eprintln!("hook {}: its pattern fits {} times, not once", w[0], hits.len()); exit(1) }
        let ad = 0x0200_0000 + (hits[0] + 4 * at) as u32;
        eprintln!("hook {} at {ad:08X}", w[0]);
        found.insert(ad, w[0].to_string());
    }
    found
}

fn word_at(d: &[u8], o: usize) -> u32 { u32::from_le_bytes(d[o..o + 4].try_into().unwrap()) }
fn word(d: &[u8], a: u32) -> u32 {
    let (b, _, off) = region(a).expect("address outside code regions");
    let o = (a - b + off) as usize;
    u32::from_le_bytes(d[o..o + 4].try_into().unwrap())
}
fn in_code(a: u32) -> bool { region(a).is_some() && a & 3 == 0 && !(cfg().name == "arm9" && a >= cfg().loose_limit) }

fn main() {
    let a: Vec<String> = std::env::args().collect();
    if a.len() >= 3 && a[1] == "--one" {
        let w = u32::from_str_radix(a[2].trim_start_matches("0x"), 16).unwrap();
        let addr = a.get(3).map(|s| u32::from_str_radix(s.trim_start_matches("0x"), 16).unwrap()).unwrap_or(0x0200_1000);
        let l = lift::lift(addr, w);
        print!("{}", l.code);
        println!("/* ends={} bad={} targets={:x?} */", l.ends, l.bad, l.targets);
        return;
    }
    if a.len() < 3 { eprintln!("usage: armlift [arm9|arm7] <binary> <outdir>"); exit(2); }
    let (which, bin, out) = if a.len() >= 4 { (a[1].as_str(), &a[2], &a[3]) } else { ("arm9", &a[1], &a[2]) };
    let d = fs::read(bin).expect("read binary");
    CFG.set(if which == "arm7" { arm7_cfg() } else { arm9_cfg(&d) }).ok().unwrap();
    fs::create_dir_all(out).unwrap();

    // ---- discovery ----
    let mut insns: BTreeMap<u32, lift::Lifted> = BTreeMap::new();
    let mut leaders: BTreeSet<u32> = BTreeSet::new();
    let mut work: Vec<u32> = cfg().roots.clone();
    for &r in &cfg().roots { leaders.insert(r); }
    for &(b, sz, _) in &cfg().regions {
        let mut a0 = b;
        while a0 < b + sz {
            let w = word(&d, a0);
            if (w & 0xFFFF_4000) == 0xE92D_4000 { work.push(a0); leaders.insert(a0); }
            a0 += 4;
        }
    }
    let mut thumb_targets: BTreeSet<u32> = BTreeSet::new();
    let mut pass = 0;
    let code_limit: u32 = std::env::var("ARMLIFT_CODE_LIMIT").ok().and_then(|v| u32::from_str_radix(v.trim_start_matches("0x"), 16).ok()).unwrap_or(cfg().loose_limit);
    loop {
        while let Some(mut ad) = work.pop() {
            while in_code(ad) && !insns.contains_key(&ad) {
                let w = word(&d, ad);
                let l = lift::lift(ad, w);
                let (ends, nl, tg) = (l.ends, l.next_is_leader, l.targets.clone());
                // switch tables: add<cc> pc, pc, rX, lsl #2 followed by a run of branches
                if (w & 0x0FFF_F000) == 0x008F_F000 || (w & 0x0FFF_F000) == 0x028F_F000 {
                    // the code after a computed jump (jump tables, unrolled loops such as libgcc division) is only reachable through it
                    if in_code(ad + 4) { leaders.insert(ad + 4); work.push(ad + 4); }
                    let mut t = ad + 8;
                    while in_code(t) && (word(&d, t) & 0x0F00_0000) == 0x0A00_0000 && t < ad + 8 + 4 * 512 {
                        leaders.insert(t); work.push(t); t += 4;
                    }
                    // bounded table (`cmp rX, #n` before the jump): every slot 0..=n is an entry, even non-branch ones such as `pop {.., pc}`
                    let pw = word(&d, ad - 4);
                    if (pw & 0x0FF0_F000) == 0x0350_0000 && (pw & 0xF00) == 0 {
                        for k in 0..=(pw & 0xFF) { let e = ad + 8 + 4 * k; if in_code(e) && e < ad + 8 + 4 * 512 { leaders.insert(e); work.push(e); } }
                    }
                }
                // `mov lr, pc` / `add lr, pc, #n`: the instruction two words ahead is a return point of an indirect call
                if (w & 0x0FFF_FFFF) == 0x01A0_E00F { leaders.insert(ad + 8); work.push(ad + 8); }
                if (w & 0x0FFF_FF00) == 0x028F_E000 { let t = ad.wrapping_add(8).wrapping_add((w & 0xFF).rotate_right(((w >> 8) & 15) * 2)); if in_code(t) { leaders.insert(t); work.push(t); } }
                // `ldr lr, =label` followed by an indirect jump (OS_IrqHandler style): the literal is a return point
                if (w & 0x0F7F_F000) == 0x051F_E000 || (w & 0x0FFF_F000) == 0x059F_E000 {
                    let imm = w & 0xFFF; let lit = if w & (1 << 23) != 0 { ad + 8 + imm } else { ad + 8 - imm };
                    if in_code(lit) { let v = word(&d, lit); if in_code(v & !1) && v & 1 == 0 { leaders.insert(v); work.push(v); } }
                }
                insns.insert(ad, l);
                for t in tg {
                    if t & 1 == 1 { thumb_targets.insert(t & !1); } else if in_code(t) { leaders.insert(t); work.push(t); }
                }
                if nl { leaders.insert(ad + 4); work.push(ad + 4); }
                if ends { break; }
                ad += 4;
            }
        }
        // data pointers into discovered code become leaders (function tables, vtables, switch tables)
        let mut added = 0;
        let mut ps: Vec<u32> = vec![];
        for &(b, sz, _) in &cfg().regions { let mut x = b; while x < b + sz { ps.push(x); x += 4; } }
        for p in ps {
            if !insns.contains_key(&p) {
                let v = word(&d, p);
                let t = v & !1;
                if v & 2 == 0 && in_code(t) && v & 1 == 0 && insns.contains_key(&t) && leaders.insert(t) { added += 1; }
                else if v & 2 == 0 && in_code(t) && v & 1 == 0 && !insns.contains_key(&t) {
                    // pointer to undiscovered code: accept only if it looks like a function start
                    let w = word(&d, t);
                    // function-pointer tables (ctor lists, vtables): accept targets inside the code area that begin like a function
                    let looks = (w & 0xFFFF_4000) == 0xE92D_4000 || w == 0xE12F_FF1E || (w & 0xFFFF_F000) == 0xE59F_C000 || (w & 0xFFFF_0000) == 0xE59F_0000;
                    let prev_ok = !insns.contains_key(&(t - 4)) || insns[&(t - 4)].ends;
                    if t < code_limit && (looks || (prev_ok && w != 0 && (w >> 28) < 0xF && (w >> 25) & 7 != 6 && (w >> 25) & 7 != 7)) {
                        leaders.insert(t); work.push(t); added += 1;
                    }
                }
            }
        }
        pass += 1;
        if added == 0 || pass > 60 { break; }
        if work.is_empty() { break; }
    }
    let bad = insns.values().filter(|l| l.bad).count();
    eprintln!("discovered {} instructions, {} leaders, {} undecodable, {} thumb targets {:x?}", insns.len(), leaders.len(), bad, thumb_targets.len(), thumb_targets);

    // ---- emission ----
    let name = cfg().name;
    let mut blocks: Vec<u32> = leaders.iter().copied().filter(|l| insns.contains_key(l)).collect();
    blocks.sort();
    let regs = &cfg().regions;
    // the two places of the battle result that add the experience / AP gain: `ldr/ldrh ...` followed by `add rX, rX, r0` (same code in both builds, other addresses)
    let find = |a: u32, b: u32| -> u32 { (0..d.len().saturating_sub(7)).step_by(4).find(|&o| word_at(&d, o) == a && word_at(&d, o + 4) == b).map(|o| 0x0200_0000 + o as u32 + 4).unwrap_or(0) };
    let hooks: [u32; 2] = if name == "arm9" { [find(0xE191_10B7, 0xE083_3000), find(0xE591_20C4, 0xE082_2000)] } else { [0, 0] };
    // the game's glyph routine (draws one letter into a tile canvas): found by its first instruction words, the same in both builds; HD text hooks its entry
    let glyph_entry: u32 = if name == "arm9" {
        let pat = [0xE92D_4FF8u32, 0xE24D_D010, 0xE591_4008, 0xE1A0_61C2, 0xE004_0493, 0xE591_5004, 0xE591_3010, 0xE025_4596];
        (0..d.len().saturating_sub(31)).step_by(4).find(|&o| pat.iter().enumerate().all(|(k, &w)| word_at(&d, o + 4 * k) == w)).map(|o| 0x0200_0000 + o as u32).unwrap_or(0)
    } else { 0 };
    // its one unconditional `pop {r3-fp, pc}` is the end of a glyph: HD text finishes the glyph there
    let glyph_exit: u32 = if glyph_entry != 0 { (0..0xC0u32).map(|k| glyph_entry + 4 * k).find(|&a| word(&d, a) == 0xE8BD_8FF8).unwrap_or(0) } else { 0 };
    if name == "arm9" { eprintln!("glyph routine at {glyph_entry:08X}, end {glyph_exit:08X}"); }
    // the canvas blit (copies a ready-made 4 bit picture, e.g. a letter drawn earlier into a cache, into a tile canvas; the battle panel's numbers come this way):
    // found by its first instruction words; HD text hooks its entry and its one unconditional `pop {r4-fp, pc}`
    let blit_entry: u32 = if name == "arm9" {
        let pat = [0xE92D_4FF0u32, 0xE24D_D00C, 0xE1A0_41C1, 0xE3A0_60C0, 0xE1A0_2182, 0xE082_2FA2, 0xE1A0_70C2, 0xE59D_2038];
        (0..d.len().saturating_sub(31)).step_by(4).find(|&o| pat.iter().enumerate().all(|(k, &w)| word_at(&d, o + 4 * k) == w)).map(|o| 0x0200_0000 + o as u32).unwrap_or(0)
    } else { 0 };
    let blit_exit: u32 = if blit_entry != 0 { (0..0xC0u32).map(|k| blit_entry + 4 * k).find(|&a| word(&d, a) == 0xE8BD_8FF0).unwrap_or(0) } else { 0 };
    if name == "arm9" { eprintln!("canvas blit at {blit_entry:08X}, end {blit_exit:08X}"); }
    // the message parser's delay after each letter: `add r0, r2, #0x3000 / ldrb r0, [r0, #0xce2] / cmp r0, #0` (same words in both builds); the "Faster messages" cheat shortens it
    let msg_delay: u32 = if name == "arm9" { (0..d.len().saturating_sub(11)).step_by(4).find(|&o| word_at(&d, o) == 0xE282_0A03 && word_at(&d, o + 4) == 0xE5D0_0CE2 && word_at(&d, o + 8) == 0xE350_0000).map(|o| 0x0200_0000 + o as u32 + 4).unwrap_or(0) } else { 0 };
    if name == "arm9" { eprintln!("message delay load at {msg_delay:08X}"); }
    // loading a save: `ldrb r1, [r1, #0x377] / mov r4, #0 / strb r1, [r0, #0x3b]` puts the save's language into the option block right before
    // the text files of that language are loaded; the language setting takes its place
    let save_lang: u32 = if name == "arm9" { (0..d.len().saturating_sub(11)).step_by(4).find(|&o| word_at(&d, o) == 0xE5D1_1377 && word_at(&d, o + 8) == 0xE5C0_103B).map(|o| 0x0200_0000 + o as u32 + 8).unwrap_or(0) } else { 0 };
    if name == "arm9" { eprintln!("save language store at {save_lang:08X}"); }
    let named = if name == "arm9" { named_hooks(&d) } else { BTreeMap::new() };
    for (ad, n) in &named { if !insns.contains_key(ad) { eprintln!("hook {n}: no code was found at {ad:08X}"); exit(1) } }
    let mut decls = String::from("#pragma once\n#include \"arm_rt.h\"\n");
    if name == "arm9" { decls.push_str("#include \"hooks.h\"\n"); }
    let mut tabs: Vec<String> = regs.iter().enumerate().map(|(i, _)| format!("static const ArmBlock {name}_tab{i}[] = {{\n")).collect();
    for (fi, chunk) in blocks.chunks(BLOCKS_PER_FILE).enumerate() {
        let mut f = String::from("#include \"arm_rt.h\"\n#include \"blocks.h\"\n");
        for &start in chunk {
            writeln!(decls, "uint32_t B_{start:08X}(Cpu *c);").unwrap();
            // body first, so mid-block entry labels can be listed in the prologue
            let mut body = String::new();
            let mut addrs: Vec<u32> = vec![];
            let mut ad = start;
            loop {
                let l = match insns.get(&ad) { Some(l) => l, None => { writeln!(body, "  return 0x{ad:08X}u; /* undiscovered */").unwrap(); break; } };
                addrs.push(ad);
                writeln!(body, "L_{ad:08X}: /* {:08X} */", word(&d, ad)).unwrap();
                // Cheat hooks: the experience / AP gain `add rX, rX, r0` of the battle result can be shifted left by the cheat multiplier (cheat_shift[]);
                // the Action Replay codes patch this instruction in memory, which cannot work in recompiled code. ARM9 only, EU ROM addresses.
                let hook = if name == "arm9" { hooks.iter().position(|&h| h == ad) } else { None };
                if let Some(n) = named.get(&ad).filter(|n| !n.starts_with('@')) { writeln!(body, "  {{ uint32_t to = rt_hook_{n}(c); if (to) return to; }}").unwrap(); }
                if ad == glyph_entry && ad != 0 { body.push_str("  rt_glyph_hook(c);\n"); }
                if ad == glyph_exit && ad != 0 { body.push_str("  rt_glyph_done(c);\n"); }
                if ad == blit_entry && ad != 0 { body.push_str("  rt_blit_hook(c);\n"); }
                if ad == blit_exit && ad != 0 { body.push_str("  rt_glyph_done(c);\n"); }
                if ad == save_lang && ad != 0 { body.push_str("  R[1] = rt_save_language(R[1]);\n"); }
                match hook {
                    Some(k) if l.code.contains("r = a + b;") => body.push_str(&l.code.replace("r = a + b;", &format!("r = rt_cheat_add(a, b, cheat_shift[{k}]);"))),
                    _ => body.push_str(&l.code),
                }
                if ad == msg_delay && ad != 0 { body.push_str("  R[0] = rt_msg_delay(R[0]);\n"); }
                if l.ends { break; }
                ad += 4;
                if leaders.contains(&ad) || !insns.contains_key(&ad) { writeln!(body, "  return 0x{ad:08X}u;").unwrap(); break; }
            }
            for &x in &addrs {
                let ri = regs.iter().position(|&(b, sz, _)| x >= b && x < b + sz).unwrap();
                writeln!(tabs[ri], "  [0x{:X}] = B_{start:08X},", (x - regs[ri].0) >> 2).unwrap();
            }
            writeln!(f, "uint32_t B_{start:08X}(Cpu *c) {{\n  uint32_t *R = c->r;").unwrap();
            if addrs.len() > 1 {
                writeln!(f, "  if (c->pc_in != 0x{start:08X}u) switch (c->pc_in) {{").unwrap();
                for &x in &addrs[1..] { writeln!(f, "    case 0x{x:08X}u: goto L_{x:08X};", x = x).unwrap(); }
                writeln!(f, "    default: break;\n  }}").unwrap();
            }
            f.push_str(&body);
            f.push_str("}\n");
        }
        fs::write(format!("{out}/{name}_{fi:03}.c"), f).unwrap();
    }
    let mut t = String::from("#include \"blocks.h\"\n");
    for tab in &mut tabs { tab.push_str("};\n"); t.push_str(tab); }
    writeln!(t, "const CodeRegion {name}_regions[] = {{").unwrap();
    for (i, &(b, sz, _)) in regs.iter().enumerate() { writeln!(t, "  {{ 0x{b:08X}u, 0x{sz:X}u, {name}_tab{i} }},").unwrap(); }
    t.push_str("};\n");
    for (ad, n) in &named { writeln!(t, "const uint32_t rt_at_{} = 0x{ad:08X}u;", n.trim_start_matches('@')).unwrap(); }
    writeln!(decls, "extern const CodeRegion {name}_regions[];\n#define {}_NREGIONS {}", name.to_uppercase(), regs.len()).unwrap();
    fs::write(format!("{out}/{name}_tables.c"), t).unwrap();
    fs::write(format!("{out}/blocks.h"), decls).unwrap();
    eprintln!("wrote {} blocks in {} files to {out}", blocks.len(), blocks.chunks(BLOCKS_PER_FILE).count());
}
