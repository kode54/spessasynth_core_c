#!/usr/bin/env node
/**
 * Scans a MIDI share for XG files and catalogs the effects they use, to pick
 * a real-world test corpus for the XG DSP port. Also detects XG bulk dumps
 * (F0 43 0n 4C) and flags files whose part/effect/system parameters arrive via
 * bulk — the candidates improved by bulk-dump support.
 *
 * It does a fast binary scan for the XG SysEx data signatures (43 1n 4C for
 * parameter changes, 43 0n 4C for bulk dumps) rather than a full MIDI parse.
 * Bulk dumps are checksum-validated and address-classified, so false positives
 * are rare. "Bulk-only parts" are parts that get a bulk part dump but no 1n
 * part message: before bulk support their program/params were dropped entirely.
 *
 * Usage:
 *   node harness/tools/midi_share_scanner.mjs --dir /mnt/music/midi/kode54/MIDI/SNDTRACK/FF7/XG
 *   node harness/tools/midi_share_scanner.mjs --dir /mnt/music/midi --xg-only --out catalog.json
 *   node harness/tools/midi_share_scanner.mjs --dir /mnt/music/midi --bulk-only --out bulk_candidates.json
 *
 * Options:
 *   --dir DIR      root to walk (required)
 *   --out FILE     write the full catalog JSON here (default: share_catalog.json)
 *   --xg-only      only catalog files that contain XG SysEx
 *   --bulk-only    only catalog files with supported bulk dumps (system/effect/part)
 *   --limit N      stop after N files (for sampling the big share)
 *   --corpus DIR   copy a diverse XG subset (one per effect type, plus bulk candidates) into DIR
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
const BULK_ONLY = args.includes("--bulk-only");
const LIMIT = parseInt(opt("limit", "0"), 10);
const CORPUS = opt("corpus", null);
if (!ROOT) {
    console.error("usage: midi_share_scanner.mjs --dir DIR [--xg-only] [--bulk-only] [--out FILE] [--limit N] [--corpus DIR]");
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

// Classify a bulk dump by its address, matching the engine's ss_sysex_yamaha_bulk:
// system/effect/part are fully applied; partExt (extended part block, addr_lo != 0)
// applies its matrix/controller/portamento subset (0x4d-0x68) and ignores scale
// tuning etc.; insertion/eq/ad/drum are ignored. The standard part block is addr_lo 0.
function bulkKind(a1, a2, a3) {
    if (a1 === 0x00 && a2 === 0x00 && a3 === 0x00) return "system";
    if (a1 === 0x02 && a2 === 0x01) return "effect";
    if (a1 === 0x08) return a3 === 0x00 ? "part" : "partExt";
    if (a1 === 0x03) return "insertion";
    if (a1 === 0x02 && a2 === 0x40) return "eq";
    if (a1 === 0x10) return "ad";
    if ((a1 >> 4) === 3) return "drum";
    return "other";
}
const SUPPORTED_BULK = new Set(["system", "effect", "part", "partExt"]);

// Scan a buffer for the XG data signatures. In a MIDI file a SysEx event is
// F0 <VLQ length> 43 <mode> 4C ..., so match the data signature directly rather
// than F0-adjacent bytes (the wire format).
function scan(buf) {
    const res = { xg: false, reverb: new Set(), chorus: new Set(), variation: new Set(),
                  variationConnection: new Set(), dryLevel: false, eq: false,
                  paramParts: new Set(),
                  bulk: false, bulkCount: 0, bulkBadChecksum: 0, bulkKinds: {},
                  bulkParts: new Set(), bulkPrograms: {},
                  bulkReverb: new Set(), bulkChorus: new Set(), bulkVariation: new Set(),
                  bulkSupported: false };
    for (let i = 0; i + 6 < buf.length; i++) {
        if (buf[i] !== 0x43 || buf[i + 2] !== 0x4C) continue;
        const mode = buf[i + 1] & 0xF0;
        if (mode === 0x10) {
            // Parameter change (device 1n).
            res.xg = true;
            const a1 = buf[i + 3], a2 = buf[i + 4], a3 = buf[i + 5];
            if (a1 === 0x02 && a2 === 0x01) {
                const type = (buf[i + 6] << 8) | (buf[i + 7] ?? 0);
                if (a3 === 0x00) res.reverb.add(type);
                else if (a3 === 0x20) res.chorus.add(type);
                else if (a3 === 0x40) res.variation.add(type);
                else if (a3 === 0x5A) res.variationConnection.add(buf[i + 6]);
            } else if (a1 === 0x08) {
                res.paramParts.add(a2);
                if (a3 === 0x11) res.dryLevel = true;
            } else if (a1 === 0x03 && a2 === 0x00) {
                res.eq = true; // EQ block
            }
        } else if (mode === 0x00) {
            // Bulk dump: 43 00 4C <size:2> <addr:3> <data> <checksum> [F7].
            if (i + 8 >= buf.length) continue;
            // XG bulk size bytes are 7-bit; a high bit here means a false positive.
            if (buf[i + 3] >= 0x80 || buf[i + 4] >= 0x80) continue;
            const a1 = buf[i + 5], a2 = buf[i + 6], a3 = buf[i + 7];
            const kind = bulkKind(a1, a2, a3);
            if (kind === "other") continue; // unrecognized address -> likely a false positive
            const size = ((buf[i + 3] & 0x7f) << 7) | (buf[i + 4] & 0x7f);
            const csIndex = i + 8 + size;
            if (csIndex >= buf.length) continue; // dump runs past the buffer
            let sum = 0;
            for (let k = i + 3; k < csIndex; k++) sum += buf[k];
            if (((0x80 - (sum & 0x7f)) & 0x7f) !== buf[csIndex]) { res.bulkBadChecksum++; continue; }
            res.xg = true;
            res.bulk = true;
            res.bulkCount++;
            res.bulkKinds[kind] = (res.bulkKinds[kind] ?? 0) + 1;
            if (SUPPORTED_BULK.has(kind)) res.bulkSupported = true;
            const d = i + 8;
            if (kind === "part") {
                res.bulkParts.add(a2);
                if (size > 3) res.bulkPrograms[a2] = buf[d + 3];
            } else if (kind === "effect") {
                // A type is present only when the dump starts at the type address.
                if (a3 === 0x00 && size >= 2) res.bulkReverb.add((buf[d] << 8) | buf[d + 1]);
                else if (a3 === 0x20 && size >= 2) res.bulkChorus.add((buf[d] << 8) | buf[d + 1]);
                else if (a3 === 0x40 && size >= 2) res.bulkVariation.add((buf[d] << 8) | buf[d + 1]);
            }
            i = csIndex; // skip the payload; the loop's i++ steps past the checksum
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
    if (BULK_ONLY && !r.bulkSupported) continue;
    if (r.xg) xgCount++;
    const bulkOnlyParts = [...r.bulkParts].filter(p => !r.paramParts.has(p)).sort((a, b) => a - b);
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
        bulk: r.bulk,
        bulkCount: r.bulkCount,
        bulkBadChecksum: r.bulkBadChecksum,
        bulkKinds: r.bulkKinds,
        bulkSupported: r.bulkSupported,
        bulkParts: [...r.bulkParts].sort((a, b) => a - b),
        bulkOnlyParts,
        bulkPrograms: r.bulkPrograms,
        bulkReverb: [...r.bulkReverb],
        bulkChorus: [...r.bulkChorus],
        bulkVariation: [...r.bulkVariation],
    });
    if (count % 5000 === 0) console.error(`scanned ${count} (${xgCount} XG)...`);
}

fs.writeFileSync(OUT, JSON.stringify(catalog, null, 1));
console.log(`scanned ${count} files, ${xgCount} XG; catalog -> ${OUT}`);

// Bulk-dump inventory.
const withBulk = catalog.filter(c => c.bulk);
const supported = catalog.filter(c => c.bulkSupported);
const bulkOnlyFiles = catalog.filter(c => c.bulkOnlyParts.length);
console.log(`bulk: ${withBulk.length} files with dumps; ${supported.length} improved (supported system/effect/part); ${bulkOnlyFiles.length} with bulk-only parts`);
const kindTotals = {};
let badCs = 0;
for (const c of catalog) {
    for (const [k, n] of Object.entries(c.bulkKinds)) kindTotals[k] = (kindTotals[k] ?? 0) + n;
    badCs += c.bulkBadChecksum;
}
const kindOrder = Object.entries(kindTotals).sort((a, b) => b[1] - a[1]);
if (kindOrder.length)
    console.log("bulk kinds (dump counts): " + kindOrder.map(([k, n]) => `${k}(${n})`).join(" "));
if (badCs) console.log(`checksum-rejected signature matches (false positives / corrupt): ${badCs}`);

// Effect-type coverage summary (1n parameter changes + bulk dumps).
const coverage = { reverb: new Map(), chorus: new Map(), variation: new Map() };
const bump = (map, t) => map.set(t, (map.get(t) ?? 0) + 1);
for (const c of catalog) {
    for (const t of c.reverb) bump(coverage.reverb, t);
    for (const t of c.chorus) bump(coverage.chorus, t);
    for (const t of c.variation) bump(coverage.variation, t);
    for (const t of c.bulkReverb) bump(coverage.reverb, t);
    for (const t of c.bulkChorus) bump(coverage.chorus, t);
    for (const t of c.bulkVariation) bump(coverage.variation, t);
}
const hex = (t) => "0x" + t.toString(16).padStart(4, "0");
for (const [kind, map] of Object.entries(coverage)) {
    const sorted = [...map.entries()].sort((a, b) => b[1] - a[1]);
    console.log(`${kind}: ${sorted.length} types — ` +
        sorted.slice(0, 12).map(([t, n]) => `${hex(t)}(${n})`).join(" "));
}

// Ranked list of the files most improved by bulk support: bulk-only parts first
// (their program/params were dropped entirely before), then dump count.
const candidates = supported.slice().sort((a, b) =>
    (b.bulkOnlyParts.length - a.bulkOnlyParts.length) ||
    (b.bulkCount - a.bulkCount) ||
    (b.bytes - a.bytes));
if (candidates.length) {
    console.log(`\ntop bulk-improved candidates (bulk-only parts / dumps):`);
    for (const c of candidates.slice(0, 20))
        console.log(`  ${String(c.bulkOnlyParts.length).padStart(2)} parts, ${String(c.bulkCount).padStart(2)} dumps  ${c.file}`);
}

// Optionally copy a diverse subset: one file per distinct effect type, plus the
// strongest bulk-improved candidates.
if (CORPUS) {
    fs.mkdirSync(CORPUS, { recursive: true });
    const picked = new Set();
    const copy = (c) => {
        const dest = path.join(CORPUS, c.file.replaceAll("/", "__"));
        try { fs.copyFileSync(path.join(ROOT, c.file), dest); picked.add(c.file); } catch {}
    };
    const seen = { reverb: new Set(), chorus: new Set(), variation: new Set() };
    // Prefer FF7/XG files, then anything covering a new type (1n or bulk).
    const ordered = [...catalog].sort((a, b) =>
        (b.file.includes("FF7/XG") ? 1 : 0) - (a.file.includes("FF7/XG") ? 1 : 0));
    for (const c of ordered) {
        if (!c.xg) continue;
        let novel = false;
        for (const kind of ["reverb", "chorus", "variation"]) {
            const bulkKey = "bulk" + kind[0].toUpperCase() + kind.slice(1);
            for (const t of c[kind]) if (!seen[kind].has(t)) { seen[kind].add(t); novel = true; }
            for (const t of c[bulkKey]) if (!seen[kind].has(t)) { seen[kind].add(t); novel = true; }
        }
        if (novel || c.file.includes("FF7/XG")) copy(c);
    }
    // Strongest bulk candidates (most bulk-only parts), capped to stay manageable.
    const bulkCands = catalog.filter(c => c.bulkOnlyParts.length)
        .sort((a, b) => b.bulkOnlyParts.length - a.bulkOnlyParts.length);
    let bulkPicked = 0;
    for (const c of bulkCands) {
        if (bulkPicked >= 40) break;
        if (!picked.has(c.file)) { copy(c); bulkPicked++; }
    }
    console.log(`copied ${picked.size} files -> ${CORPUS}`);
}