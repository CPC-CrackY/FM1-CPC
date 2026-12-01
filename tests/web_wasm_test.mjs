// SPDX-License-Identifier: GPL-3.0-only
// web/fm1cpc.wasm (host/drive_web.c, built by host/build_web.sh): the firmware's app as the emulator page
// runs it, driven here without a browser. Checks the exports web/emu.js uses, a boot, a song in and out
// (the example song comes back byte for byte), the YM6 export (byte-identical to assets/songs/neon_cpc.ym,
// which the native tool wrote) and that PLAY makes sound. Run from the repo root:
//   node tests/web_wasm_test.mjs
import {readFileSync, existsSync} from "node:fs";
import {BUTTONS} from "../web/emu.js";

let failed = 0;
const ok = (c, msg) => { console.log(`  ${c ? "ok  " : "FAIL"} ${msg}`); if (!c) failed++; };

if (!existsSync("web/fm1cpc.wasm")) {
    console.log("web/fm1cpc.wasm: skipped (not built: sh host/build_web.sh)");
    process.exit(0);
}
const {instance} = await WebAssembly.instantiate(readFileSync("web/fm1cpc.wasm"), {});
const x = instance.exports;

const used = ["web_boot", "web_run", "web_audio_take", "web_audio_buf", "web_fb", "web_fb_gen", "web_nor",
    "web_nor_size", "web_store_writes", "web_set_buttons", "web_set_keys", "web_turn", "web_set_master",
    "web_lit_buttons", "web_lit_keys", "web_glow", "web_play_red", "web_midi_in", "web_midi_out", "web_sx_in_buf",
    "web_sx_in", "web_sx_busy", "web_sx_out", "web_sx_out_len", "web_sx_out_clear", "web_playing", "web_view",
    "web_io", "web_io_size", "web_song_read", "web_song_write", "web_ym6", "web_guard_trips", "memory"];
ok(used.every(n => n in x), `exports what web/emu.js and the tests use (${used.length})`);

x.web_boot(1);
x.web_run(300);
ok(x.web_fb_gen() > 0, "boots and draws the screen");
ok(x.web_playing() === 0, "silent at boot");

const song = readFileSync("assets/songs/neon_cpc.fm1c"), ym = readFileSync("assets/songs/neon_cpc.ym");
const io = () => new Uint8Array(x.memory.buffer, x.web_io(), x.web_io_size());
io().set(song);
ok(x.web_song_read(song.length) === 0, "reads the example song (FM1C)");
const n = x.web_song_write();
ok(n === song.length && Buffer.compare(Buffer.from(io().subarray(0, n)), song) === 0, "writes it back byte for byte");

const m = x.web_ym6();
ok(m === ym.length, `YM6 export is ${m} bytes (assets/songs/neon_cpc.ym: ${ym.length})`);
ok(Buffer.compare(Buffer.from(io().subarray(0, m)), ym) === 0, "YM6 export is byte-identical to the native tool's");
ok(Buffer.from(io().subarray(0, 12)).toString("latin1") === "YM6!LeOnArD!", "it starts with YM6!LeOnArD!");

const press = name => { x.web_set_buttons(1 << BUTTONS.indexOf(name)); x.web_run(120); x.web_set_buttons(0); x.web_run(120); };
x.web_audio_take(1 << 20);
press("HOME");                                       // the first press ends the boot intro
press("PLAY");
ok(x.web_playing() === 1, "PLAY starts the song");
x.web_run(2000);
let peak = 0, bad = 0, total = 0;
for (let k; (k = x.web_audio_take(4096)) > 0;) {
    const a = new Float32Array(x.memory.buffer, x.web_audio_buf(), k * 2);
    for (const v of a) { if (!Number.isFinite(v)) bad++; peak = Math.max(peak, Math.abs(v)); }
    total += k;
}
ok(total > 0 && bad === 0 && peak > 0.01 && peak <= 1.0001, `plays: ${total} frames, peak ${peak.toFixed(3)}`);
ok(x.web_guard_trips() === 0, "the safety net did not trip");
press("PLAY");
ok(x.web_playing() === 0, "PLAY again stops it");

console.log(failed ? `WEB WASM TESTS FAILED (${failed})` : "web wasm tests passed");
process.exit(failed ? 1 : 0);
