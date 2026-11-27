#!/usr/bin/env node
/**
 * Scans a MIDI share for XG files and catalogs the effects they use, to pick
 * a real-world test corpus for the XG DSP port.
 *
 * It does a fast binary scan for the XG parameter-change SysEx signature
 * (F0 43 1n 4C) rather than a full MIDI parse: enough to flag XG files and
 * read the effect-block type selections (addr1=0x02, addr2=0x01).
 *
 * Usage:
 *   node tools/midi_share_scanner.mjs --dir /mnt/music/midi/kode54/MIDI/SNDTRACK/FF7/XG
 *   node tools/midi_share_scanner.mjs --dir /mnt/music/midi --xg-only --out catalog.json
 *
 * Options:
 *   --dir DIR      root to walk (required)
 *   --out FILE     write the full catalog JSON here (default: share_catalog.json)
 *   --xg-only      only catalog files that contain XG SysEx
 *   --limit N      stop after N files (for sampling the big share)
 *   --corpus DIR   copy a diverse XG subset (one per effect type) into DIR
 */
import * as fs from "node:fs";
import * as path from "node:path";

const args = process.argv.slice(2);
function opt(name, def) {
    const i = args.indexOf("--" + name);
    return i >= 0 && args[i + 1] ? args[i + 1] : def;
}
const ROOT = opt("dir", null);
const OUT = opt("out", "share_catalog.json");
const XG_ONLY = args.includes("--xg-only");
const LIMIT = parseInt(opt("limit", "0"), 10);
const CORPUS = opt("corpus", null);
if (!ROOT) {
    console.error("usage: midi_share_scanner.mjs --dir DIR [--xg-only] [--out FILE] [--limit N] [--corpus DIR]");
    process.exit(2);
}

function* walk(dir) {
    let entries;
    try { entries = fs.readdirSync(dir, { withFileTypes: true }); }
    catch { return; }
    for (const e of entries) {
        const p = path.join(dir, e.name);
        if (e.isDirectory()) yield* walk(p);
        else if (/\.(mid|midi)$/i.test(e.name)) yield p;
    }
}

// Scan a buffer for the XG parameter-change data signature (43 1n 4C). In a
// MIDI file the SysEx event is F0 <VLQ length> 43 1n 4C ..., so match the data
// signature directly rather than F0-adjacent bytes (the wire format).
function scan(buf) {
    const res = { xg: false, reverb: new Set(), chorus: new Set(), variation: new Set(),
                  variationConnection: new Set(), dryLevel: false, eq: false };
    for (let i = 0; i + 6 < buf.length; i++) {
        if (buf[i] !== 0x43 || buf[i + 2] !== 0x4C) continue;
        if ((buf[i + 1] & 0xF0) !== 0x10) continue; // parameter change (device 1n)
        res.xg = true;
        const a1 = buf[i + 3], a2 = buf[i + 4], a3 = buf[i + 5];
        if (a1 === 0x02 && a2 === 0x01) {
            const type = (buf[i + 6] << 8) | (buf[i + 7] ?? 0);
            if (a3 === 0x00) res.reverb.add(type);
            else if (a3 === 0x20) res.chorus.add(type);
            else if (a3 === 0x40) res.variation.add(type);
            else if (a3 === 0x5A) res.variationConnection.add(buf[i + 6]);
        } else if (a1 === 0x08 && a3 === 0x11) {
            res.dryLevel = true;
        } else if (a1 === 0x03 && a2 === 0x00) {
            res.eq = true; // EQ block
        }
    }
    return res;
}

const catalog = [];
let count = 0, xgCount = 0;
for (const file of walk(ROOT)) {
    if (LIMIT && count >= LIMIT) break;
    count++;
    let buf;
    try { buf = fs.readFileSync(file); } catch { continue; }
    const r = scan(buf);
    if (XG_ONLY && !r.xg) continue;
    if (r.xg) xgCount++;
    catalog.push({
        file: path.relative(ROOT, file),
        bytes: buf.length,
        xg: r.xg,
        reverb: [...r.reverb],
        chorus: [...r.chorus],
        variation: [...r.variation],
        variationConnection: [...r.variationConnection],
        dryLevel: r.dryLevel,
        eq: r.eq,
    });
    if (count % 5000 === 0) console.error(`scanned ${count} (${xgCount} XG)...`);
}

fs.writeFileSync(OUT, JSON.stringify(catalog, null, 1));
console.log(`scanned ${count} files, ${xgCount} XG; catalog -> ${OUT}`);

// Effect-type coverage summary.
const coverage = { reverb: new Map(), chorus: new Map(), variation: new Map() };
for (const c of catalog) {
    for (const t of c.reverb) coverage.reverb.set(t, (coverage.reverb.get(t) ?? 0) + 1);
    for (const t of c.chorus) coverage.chorus.set(t, (coverage.chorus.get(t) ?? 0) + 1);
    for (const t of c.variation) coverage.variation.set(t, (coverage.variation.get(t) ?? 0) + 1);
}
const hex = (t) => "0x" + t.toString(16).padStart(4, "0");
for (const [kind, map] of Object.entries(coverage)) {
    const sorted = [...map.entries()].sort((a, b) => b[1] - a[1]);
    console.log(`${kind}: ${sorted.length} types — ` +
        sorted.slice(0, 12).map(([t, n]) => `${hex(t)}(${n})`).join(" "));
}

// Optionally copy a diverse subset: one file per distinct effect type.
if (CORPUS) {
    fs.mkdirSync(CORPUS, { recursive: true });
    const picked = new Set();
    const seen = { reverb: new Set(), chorus: new Set(), variation: new Set() };
    // Prefer FF7/XG files, then anything covering a new type.
    const ordered = [...catalog].sort((a, b) =>
        (b.file.includes("FF7/XG") ? 1 : 0) - (a.file.includes("FF7/XG") ? 1 : 0));
    for (const c of ordered) {
        if (!c.xg) continue;
        let novel = false;
        for (const kind of ["reverb", "chorus", "variation"])
            for (const t of c[kind]) if (!seen[kind].has(t)) { seen[kind].add(t); novel = true; }
        if (novel || c.file.includes("FF7/XG")) {
            const dest = path.join(CORPUS, c.file.replaceAll("/", "__"));
            try { fs.copyFileSync(path.join(ROOT, c.file), dest); picked.add(c.file); } catch {}
        }
    }
    console.log(`copied ${picked.size} files -> ${CORPUS}`);
}