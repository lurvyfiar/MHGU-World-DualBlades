#!/usr/bin/env python3
"""
Reproducible MHW -> MHGU Switch audio asset pipeline for MHGU_World_DualBlades.

1. (Optional --extract) Unpacks MHW .nbnk banks under d:\\Games\\chunk\\sound\\wwise\\Windows
   into assets_raw/audio/<bank>/*.wem and decodes them to 48kHz 16-bit mono .wav via vgmstream-cli.
2. Preprocesses selected MHW Dual Blades WAV clips (DC removal, silence trim, soft fade,
   peak normalization without clipping, 48kHz mono PCM16 verification).
3. Encodes each clip into Switch MHGU rSoundSourceADPCM (0x79C47B59) with 256-byte aligned payload
   and verifies DSPADPCM decode SNR.
4. Builds independent rSoundBank (SBKR v4, 0x15D782FB) and rSoundRequest (SRQR v5, 0x1BCC4966)
   using isolated paths under sound\\se\\pl\\world_db\\ (zero collision with vanilla/Frontier).
5. Packages ARC\\0 v17 into:
   release/MHGU_World_DualBlades/romfs/nativeNX/arc/forge/world_db_audio.arc
6. Runs strict round-trip binary verification on ARC, ADPCM, SBKR, and SRQR tables.
"""

import argparse
import glob
import math
import os
import struct
import subprocess
import sys
import wave
import zlib

SCRIPT_DIR = os.path.dirname(os.path.abspath(__file__))
PROJECT_DIR = os.path.dirname(SCRIPT_DIR)

DEFAULT_NBNK_DIR = r"d:\Games\chunk\sound\wwise\Windows"
DEFAULT_AUDIO_DIR = os.path.join(PROJECT_DIR, "assets_raw", "audio")
DEFAULT_VGMSTREAM = os.path.join(SCRIPT_DIR, "mhw_unpacker", "vgmstream", "vgmstream-cli.exe")
DEFAULT_OUT_ARC = os.path.join(
    PROJECT_DIR,
    "release",
    "MHGU_World_DualBlades",
    "romfs",
    "nativeNX",
    "arc",
    "forge",
    "world_db_audio.arc",
)

# MHGU resource type hashes
EXT_ADPCM = 0x79C47B59  # rSoundSourceADPCM
EXT_SBKR = 0x15D782FB   # rSoundBank (SBKR v4)
EXT_SRQR = 0x1BCC4966   # rSoundRequest (SRQR v5)

# Internal resource namespace (isolated, zero conflict with vanilla or frontier_db)
BANK_PATH = r"sound\se\pl\world_db\snd_world_db"
WAVE_PREFIX = r"sound\se\pl\world_db\w"

# Proven MHGU Switch weapon SFX DSPADPCM 2-tap predictor pairs (Q11 fixed point,
# verified identical to 1-frontier-weapons/romfs/nativeNX/arc/frontier/db.arc).
WEAPON_ADPCM_COEFS = [
    (0, 0),
    (2048, 0),
    (3072, -1024),
    (4096, -2048),
    (1536, 0),
    (2560, -768),
    (3584, -1664),
    (1920, -256),
]

# Verified 80-byte SBKR wave metadata template (from db.arc: sound\se\pl\frontier_db\weapon)
# Byte +0x09 = wave gain (0..127), +0x4B = rootKey, +0x4C = keyMin, +0x4D = keyMax
SBKR_META_TEMPLATE = bytes.fromhex(
    "597bc4790057000000587f7f00c13f00"
    "0000000000000000007f007fabaaaa3e"
    "abaa2a3f0000000000005e0100000000"
    "000000007f0000000000000000000000"
    "ffff00180000d0070000000101010000"
)
assert len(SBKR_META_TEMPLATE) == 80

# Verified 132-byte SRQR request record template (from db.arc: sound\se\pl\frontier_db\weapon)
# +0x00 u16 reqId, +0x02 u8 key, +0x03 u8 vel(0x7F), +0x08 u32 actionMode(1),
# +0x1C u16 chainNext(0xFFFF), +0x1E u16 catId(1), +0x54 i32 bankIdx(0)
SRQR_REC_TEMPLATE = bytes.fromhex(
    "0000017f000000000100000002000246"
    "0100ffff1e01000004000000ffff0100"
    "ffff0000666606c0666606c000000000"
    "00000000000000002f0000002f000000"
    "00000000000000000000000000000000"
    "00000000000000000000000000000000"
    "0000c0c2ffffffff6400000000000000"
    "000000000000000000000000ffffffff"
    "00000000"
)
assert len(SRQR_REC_TEMPLATE) == 132

SRQR_HEADER_SIZE = 0x34
SRQR_RECORD_SIZE = 132
SRQR_VERSION_TAG = 0x0291DF77

# Curated Dual Blades sound bank layout:
# req_id == 0-based index, bank_slot == 1-based SBKR key (1..N)
# Tuple: (req_id, event_name, rel_wav_path, target_peak, sbkr_vol, max_dur_s, trim_lead, trim_tail, note)
EVENT_SPECS = [
    (
        0,
        "DEMON_ENTER",
        "wp02_sou_epvsp/00_73050746.wav",
        0.78,
        0x64,
        1.00,
        True,
        True,
        "MHW DB Demon Mode activation burst (12ms attack, 4.2kHz shimmer + sub-bass)",
    ),
    (
        1,
        "DEMON_EXIT",
        "wp02_sou_epvsp/04_787932027.wav",
        0.65,
        0x58,
        1.20,
        True,
        True,
        "MHW DB Demon Mode deactivation exhale (warm 1.3kHz decay)",
    ),
    (
        2,
        "DEMON_DASH",
        "wp_sou_cmn/09_943698772.wav",
        0.70,
        0x5C,
        0.36,
        True,
        True,
        "MHW DB Demon Dash swift low-mid air whoosh (tight 0.29s envelope)",
    ),
    (
        3,
        "SLASH_LIGHT",
        "wp_sou_001/01_22882109.wav",
        0.68,
        0x58,
        0.30,
        True,
        True,
        "MHW DB light steel slash (284ms, crisp 3.1kHz metallic edge)",
    ),
    (
        4,
        "SLASH_HEAVY",
        "wp_sou_004/00_56629598.wav",
        0.76,
        0x60,
        0.38,
        True,
        True,
        "MHW DB heavy/demon double-crest sweeping slash (weighty low-mid body)",
    ),
    (
        5,
        "SPIN_RUSH",
        "wp_sou_cmn/02_233694314.wav",
        0.78,
        0x64,
        0.64,
        True,
        True,
        "MHW DB Spin Rush driving two-pulse rotational whoosh (high energy)",
    ),
    (
        6,
        "FLURRY_WHOOSH",
        "wp_sou_003/07_772787118.wav",
        0.64,
        0x54,
        0.24,
        True,
        True,
        "MHW DB Blade Dance high-freq crystalline steel whoosh (5.7kHz, 62% hi)",
    ),
    (
        7,
        "SLASH_LIGHT_ALT",
        "wp_sou_002/00_115790858.wav",
        0.68,
        0x58,
        0.22,
        True,
        True,
        "MHW DB off-hand quick slash variation (217ms, crisp mid-low snap)",
    ),
    (
        8,
        "SLASH_HEAVY_ALT",
        "wp_sou_002/04_341633211.wav",
        0.76,
        0x60,
        0.46,
        True,
        True,
        "MHW DB heavy demon roundslash variation (deep punch + bright ring)",
    ),
    (
        9,
        "FLURRY_FINISHER",
        "wp02_02_sou_epvsp/01_391246975.wav",
        0.80,
        0x66,
        1.15,
        True,
        True,
        "MHW DB special finisher bass-heavy impact (wp02_02_sou_epvsp)",
    ),
]


def extract_nbnk_to_wav(nbnk_dir: str, out_dir: str, vgmstream_exe: str):
    """Parse Wwise BKHD/DIDX/DATA chunks from all .nbnk files and decode .wem -> .wav."""
    os.makedirs(out_dir, exist_ok=True)
    banks_ok = 0
    banks_skip = 0
    wem_count = 0
    wav_count = 0

    for nbnk_path in sorted(glob.glob(os.path.join(nbnk_dir, "*.nbnk"))):
        bank_name = os.path.splitext(os.path.basename(nbnk_path))[0]
        raw = open(nbnk_path, "rb").read()
        pos = 0
        chunks = {}
        while pos + 8 <= len(raw):
            tag = raw[pos : pos + 4]
            sz = struct.unpack_from("<I", raw, pos + 4)[0]
            chunks[tag] = (pos + 8, sz)
            pos += 8 + sz

        if b"DIDX" not in chunks or b"DATA" not in chunks:
            banks_skip += 1
            print(f"  [SKIP] {bank_name}.nbnk (empty bank, {len(raw)} B)")
            continue

        banks_ok += 1
        didx_off, didx_sz = chunks[b"DIDX"]
        data_off, _ = chunks[b"DATA"]
        n_wem = didx_sz // 12
        bank_out = os.path.join(out_dir, bank_name)
        os.makedirs(bank_out, exist_ok=True)

        for idx in range(n_wem):
            wem_id, w_off, w_sz = struct.unpack_from("<III", raw, didx_off + idx * 12)
            wem_bytes = raw[data_off + w_off : data_off + w_off + w_sz]
            wem_path = os.path.join(bank_out, f"{idx:02d}_{wem_id}.wem")
            wav_path = os.path.join(bank_out, f"{idx:02d}_{wem_id}.wav")
            with open(wem_path, "wb") as f:
                f.write(wem_bytes)
            wem_count += 1
            res = subprocess.run(
                [vgmstream_exe, "-o", wav_path, wem_path],
                capture_output=True,
                text=True,
            )
            if res.returncode != 0 or not os.path.isfile(wav_path):
                raise RuntimeError(f"vgmstream failed on {wem_path}: {res.stderr.strip()}")
            wav_count += 1

    print(f"[EXTRACT] banks={banks_ok}, skipped={banks_skip}, wem={wem_count}, wav={wav_count}")


def load_and_normalize_wav(
    path: str,
    target_peak: float = 0.75,
    max_dur_s: float = 0.0,
    trim_lead: bool = True,
    trim_tail: bool = True,
    target_sr: int = 48000,
):
    """Load WAV, convert to 48kHz mono float, remove DC, trim dead silence, normalize cleanly."""
    with wave.open(path, "rb") as w:
        ch = w.getnchannels()
        sw = w.getsampwidth()
        sr = w.getframerate()
        nf = w.getnframes()
        raw = w.readframes(nf)

    if sw != 2:
        raise ValueError(f"{path}: expected 16-bit PCM WAV, got {sw*8}-bit")

    vals = struct.unpack(f"<{nf * ch}h", raw)
    if ch == 1:
        mono = [v / 32768.0 for v in vals]
    else:
        mono = [sum(vals[i : i + ch]) / (ch * 32768.0) for i in range(0, len(vals), ch)]

    # Linear resample if source sample rate differs from 48kHz
    if sr != target_sr:
        out_len = max(1, int(round(len(mono) * target_sr / float(sr))))
        ratio = sr / float(target_sr)
        resampled = []
        n_in = len(mono)
        for i in range(out_len):
            src_pos = i * ratio
            i0 = int(src_pos)
            frac = src_pos - i0
            i1 = min(i0 + 1, n_in - 1)
            resampled.append(mono[i0] * (1.0 - frac) + mono[i1] * frac)
        mono = resampled
        sr = target_sr

    # Remove DC offset
    dc = sum(mono) / max(1, len(mono))
    mono = [x - dc for x in mono]

    peak = max((abs(x) for x in mono), default=0.0)
    if peak < 1e-6:
        raise ValueError(f"{path}: silent WAV clip")

    # Trim dead leading silence (keep 3ms pre-roll)
    start_idx = 0
    if trim_lead:
        lead_thr = max(0.0015, peak * 0.006)
        first = next((i for i, x in enumerate(mono) if abs(x) >= lead_thr), 0)
        start_idx = max(0, first - int(sr * 0.003))

    # Trim dead trailing silence (keep 30ms tail)
    end_idx = len(mono)
    if trim_tail:
        tail_thr = max(0.001, peak * 0.005)
        last = next((i for i in range(len(mono) - 1, start_idx, -1) if abs(mono[i]) >= tail_thr), len(mono) - 1)
        end_idx = min(len(mono), last + int(sr * 0.030))

    mono = mono[start_idx:end_idx]

    # Cap max duration if specified (apply smooth cosine fade-out)
    if max_dur_s > 0.0 and len(mono) > int(sr * max_dur_s):
        mono = mono[: int(sr * max_dur_s)]

    # Apply tiny 2ms fade-in and 25ms cosine fade-out to guarantee zero clicks/pops
    fade_in = min(int(sr * 0.002), len(mono) // 8)
    for i in range(fade_in):
        w_in = 0.5 * (1.0 - math.cos(math.pi * i / float(fade_in)))
        mono[i] *= w_in

    fade_out = min(int(sr * 0.025), len(mono) // 4)
    for i in range(fade_out):
        w_out = 0.5 * (1.0 + math.cos(math.pi * i / float(fade_out)))
        mono[len(mono) - fade_out + i] *= w_out

    # Normalize to target_peak (never clip)
    cur_peak = max((abs(x) for x in mono), default=1e-6)
    gain = target_peak / cur_peak
    pcm16 = []
    for x in mono:
        s = int(round(x * gain * 32767.0))
        if s > 32767:
            s = 32767
        elif s < -32768:
            s = -32768
        pcm16.append(s)

    return pcm16


def encode_dspadpcm_frame(samples14, yn1, yn2):
    best_err = 1 << 62
    best_hdr = 0
    best_nibs = None
    best_yn1 = yn1
    best_yn2 = yn2

    for pred_idx, (c1, c2) in enumerate(WEAPON_ADPCM_COEFS):
        ty1, ty2 = yn1, yn2
        max_res = 0
        for s in samples14:
            pred = (c1 * ty1 + c2 * ty2 + 1024) >> 11
            res = abs(s - pred)
            if res > max_res:
                max_res = res
            ty2, ty1 = ty1, s

        shift = 0
        while shift < 12 and (max_res >> shift) > 7:
            shift += 1

        cand_shifts = (shift, min(12, shift + 1)) if shift < 12 else (shift,)
        for cand_shift in cand_shifts:
            scale = 1 << cand_shift
            cy1, cy2 = yn1, yn2
            err = 0
            nibs = []
            for s in samples14:
                pred = (c1 * cy1 + c2 * cy2 + 1024) >> 11
                diff = s - pred
                q = int(round(diff / scale))
                if q > 7:
                    q = 7
                elif q < -8:
                    q = -8
                dec = ((q * scale) << 11) + 1024 + (c1 * cy1 + c2 * cy2)
                dec >>= 11
                if dec > 32767:
                    dec = 32767
                elif dec < -32768:
                    dec = -32768
                e = s - dec
                err += e * e
                if err >= best_err:
                    break
                nibs.append(q & 0xF)
                cy2, cy1 = cy1, dec
            if len(nibs) == 14 and err < best_err:
                best_err = err
                best_hdr = (pred_idx << 4) | cand_shift
                best_nibs = nibs
                best_yn1 = cy1
                best_yn2 = cy2

    frame = bytearray(8)
    frame[0] = best_hdr
    for i in range(7):
        frame[1 + i] = (best_nibs[i * 2] << 4) | best_nibs[i * 2 + 1]
    return bytes(frame), best_yn1, best_yn2


def decode_r_sound_source_adpcm(raw: bytes):
    """Independent DSPADPCM decoder for SNR verification."""
    ver, ch, u6, dsize, dur = struct.unpack_from("<IHHIf", raw, 0)
    assert ver == 2 and ch == 1 and u6 == 0x0100
    coefs_flat = struct.unpack_from("<16h", raw, 0x18)
    coefs = list(zip(coefs_flat[0::2], coefs_flat[1::2]))
    sc, sr = struct.unpack_from("<II", raw, 0x60)
    payload = raw[0x78 : 0x78 + dsize]
    assert len(payload) == dsize and dsize % 8 == 0
    out = []
    yn1 = 0
    yn2 = 0
    for foff in range(0, dsize, 8):
        hdr = payload[foff]
        pred_idx = (hdr >> 4) & 0x7
        scale = 1 << (hdr & 0xF)
        c1, c2 = coefs[pred_idx]
        for bi in range(7):
            byte = payload[foff + 1 + bi]
            for nib in ((byte >> 4) & 0xF, byte & 0xF):
                if nib >= 8:
                    nib -= 16
                dec = (((nib * scale) << 11) + 1024 + (c1 * yn1 + c2 * yn2)) >> 11
                if dec > 32767:
                    dec = 32767
                elif dec < -32768:
                    dec = -32768
                out.append(dec)
                yn2, yn1 = yn1, dec
    return out[:sc], sr, dur


def encode_r_sound_source_adpcm(samples, sr: int = 48000):
    """Encode 16-bit mono PCM into Switch MHGU rSoundSourceADPCM (256-byte aligned payload)."""
    orig_n = len(samples)
    padded = list(samples)
    rem = len(padded) % 14
    if rem:
        padded.extend([0] * (14 - rem))

    n_frames = len(padded) // 14
    adpcm = bytearray()
    yn1 = 0
    yn2 = 0
    for f in range(n_frames):
        chunk = padded[f * 14 : (f + 1) * 14]
        fr, yn1, yn2 = encode_dspadpcm_frame(chunk, yn1, yn2)
        adpcm.extend(fr)

    dsize = len(adpcm)
    aligned_payload_len = (dsize + 0xFF) & ~0xFF
    dur = orig_n / float(sr)

    hdr = bytearray(0x78)
    struct.pack_into("<IHHIf", hdr, 0x00, 2, 1, 0x0100, dsize, dur)
    hdr[0x10:0x18] = bytes([0xE1, 0x07, 0x08, 0x02, 0x0C, 0x03, 0x23, 0x00])
    flat_coefs = [v for pair in WEAPON_ADPCM_COEFS for v in pair]
    struct.pack_into("<16h", hdr, 0x18, *flat_coefs)
    struct.pack_into("<IIII", hdr, 0x60, orig_n, sr, 0, 0)
    struct.pack_into("<II", hdr, 0x70, max(0, orig_n - 1), 0)

    pad_tail = bytes(aligned_payload_len - dsize)
    return bytes(hdr) + bytes(adpcm) + pad_tail


def build_sbkr(wave_items):
    """
    Build MHGU SBKR v4 (rSoundBank, 0x15D782FB):
      Header (20 B): "SBKR" | u32 ver(4) | u32 catCount(1) | u32 waveCount(N) | u32 footerCount(0)
      Category[0] (12 B): u16 catId(1) | u16 flags(0x0800 | (N << 1)) | u32 startIdx(0) | u32 extra(0)
      Waves[N]: NUL-terminated ASCII path + 80 B metadata (rootKey=keyMin=keyMax=slot)
    """
    n = len(wave_items)
    out = bytearray()
    out.extend(struct.pack("<4sIIII", b"SBKR", 4, 1, n, 0))
    cat_flags = 0x0800 | ((n << 1) & 0x7FF)
    out.extend(struct.pack("<HHII", 1, cat_flags, 0, 0))

    for slot, wave_path, sbkr_vol in wave_items:
        out.extend(wave_path.encode("ascii") + b"\x00")
        meta = bytearray(SBKR_META_TEMPLATE)
        meta[0x09] = sbkr_vol & 0x7F
        meta[0x4B] = slot & 0xFF  # rootKey
        meta[0x4C] = slot & 0xFF  # keyMin
        meta[0x4D] = slot & 0xFF  # keyMax
        out.extend(meta)

    return bytes(out)


def build_srqr(bank_path: str, req_items):
    """
    Build MHGU SRQR v5 (rSoundRequest, 0x1BCC4966):
      Header (0x34 B):
        +0x00 "SRQR" | +0x04 ver(5) | +0x08 reqCount(N) | +0x0C..0x18 0,0,0,0
        +0x1C 0x0291DF77 | +0x20 strTableOff | +0x24..0x30 endOff (x4)
      Records[N] (N x 132 B @0x34):
        +0x00 u16 reqId | +0x02 u8 key(slot) | +0x03 u8 vel(0x7F) | +0x08 u32 actionMode(1)
        +0x1C u16 chainNext(0xFFFF) | +0x1E u16 catId(1) | +0x54 i32 bankIdx(0)
      Tail @strTableOff:
        u32(strTableOff + 4) + ASCII bank_path + NUL + 4-byte alignment padding
    """
    n = len(req_items)
    str_off = SRQR_HEADER_SIZE + n * SRQR_RECORD_SIZE
    bank_b = bank_path.encode("ascii") + b"\x00"
    tail_raw = struct.pack("<I", str_off + 4) + bank_b
    pad_len = (-len(tail_raw)) & 3
    tail = tail_raw + bytes(pad_len)
    end_off = str_off + len(tail)

    out = bytearray()
    out.extend(
        struct.pack(
            "<4s12I",
            b"SRQR",
            5,
            n,
            0,
            0,
            0,
            0,
            SRQR_VERSION_TAG,
            str_off,
            end_off,
            end_off,
            end_off,
            end_off,
        )
    )
    assert len(out) == SRQR_HEADER_SIZE

    for req_id, slot in req_items:
        rec = bytearray(SRQR_REC_TEMPLATE)
        struct.pack_into("<H", rec, 0x00, req_id)
        rec[0x02] = slot & 0xFF
        rec[0x03] = 0x7F
        struct.pack_into("<I", rec, 0x08, 1)       # actionMode = play
        struct.pack_into("<H", rec, 0x1C, 0xFFFF)  # chainNext = none
        struct.pack_into("<H", rec, 0x1E, 1)       # catId = 1
        struct.pack_into("<i", rec, 0x54, 0)       # bankIdx = 0 -> strTableOff[0]
        out.extend(rec)

    assert len(out) == str_off
    out.extend(tail)
    assert len(out) == end_off
    return bytes(out)


def build_arc_v17(entries):
    cnt = len(entries)
    data_start = 0x8000
    assert 12 + cnt * 80 <= data_start

    out = bytearray(data_start)
    struct.pack_into("<4sHH", out, 0, b"ARC\x00", 17, cnt)

    cur_off = data_start
    for i, (path_str, ext_hash, raw_data) in enumerate(entries):
        path_b = path_str.encode("ascii")
        assert len(path_b) < 64, f"ARC path too long: {path_str}"
        zdata = zlib.compress(raw_data, 6)
        flags_raw = 0x40000000 | len(raw_data)
        e_off = 12 + i * 80
        out[e_off : e_off + len(path_b)] = path_b
        struct.pack_into("<IIII", out, e_off + 64, ext_hash, len(zdata), flags_raw, cur_off)
        out.extend(zdata)
        cur_off += len(zdata)

    return bytes(out)


def verify_arc_strict(arc_path: str):
    """Independently parse and validate every ARC, ADPCM, SBKR, and SRQR invariant."""
    data = open(arc_path, "rb").read()
    magic, ver, cnt = struct.unpack_from("<4sHH", data, 0)
    assert magic == b"ARC\x00" and ver == 17, f"Bad ARC header: {magic!r}, v{ver}"
    assert cnt == len(EVENT_SPECS) + 2, f"Expected {len(EVENT_SPECS)+2} entries, got {cnt}"

    entries = []
    adpcm_paths = set()
    sbkr_raw = None
    sbkr_name = None
    srqr_raw = None
    srqr_name = None

    for i in range(cnt):
        e_off = 12 + i * 80
        name = data[e_off : e_off + 64].split(b"\x00", 1)[0].decode("ascii")
        eh, cs, fl, fo = struct.unpack_from("<IIII", data, e_off + 64)
        exp_raw = fl & 0x3FFFFFFF
        assert fo + cs <= len(data), f"Entry {i} out of bounds"
        raw = zlib.decompress(data[fo : fo + cs])
        assert len(raw) == exp_raw, f"Entry {i} raw size mismatch: {len(raw)} != {exp_raw}"
        entries.append((name, eh, raw))

        if eh == EXT_ADPCM:
            assert i < len(EVENT_SPECS), "ADPCM entries must precede SBKR/SRQR"
            ver_a, ch, u6, dsize, dur = struct.unpack_from("<IHHIf", raw, 0)
            sc, sr = struct.unpack_from("<II", raw, 0x60)
            assert ver_a == 2 and ch == 1 and u6 == 0x0100 and sr == 48000
            assert dsize % 8 == 0 and 0x78 + dsize <= len(raw)
            assert (len(raw) - 0x78) % 0x100 == 0, f"ADPCM {name} payload not 256B aligned"
            assert abs(dur - sc / float(sr)) < 1e-4
            adpcm_paths.add(name)
        elif eh == EXT_SBKR:
            assert i == len(EVENT_SPECS), "SBKR must follow all ADPCM entries"
            sbkr_name, sbkr_raw = name, raw
        elif eh == EXT_SRQR:
            assert i == len(EVENT_SPECS) + 1, "SRQR must be last entry"
            srqr_name, srqr_raw = name, raw
        else:
            raise AssertionError(f"Unexpected type hash 0x{eh:08x}")

    assert sbkr_raw is not None and srqr_raw is not None
    assert sbkr_name == BANK_PATH and srqr_name == BANK_PATH

    # Validate SBKR v4
    s_magic, s_ver, s_cats, s_waves, s_foot = struct.unpack_from("<4sIIII", sbkr_raw, 0)
    assert s_magic == b"SBKR" and s_ver == 4 and s_cats == 1 and s_waves == len(EVENT_SPECS) and s_foot == 0
    cat_id, cat_flags, cat_start, cat_extra = struct.unpack_from("<HHII", sbkr_raw, 20)
    assert cat_id == 1 and cat_flags == (0x0800 | (s_waves << 1)) and cat_start == 0 and cat_extra == 0

    pos = 32
    sbkr_by_key = {}
    for i in range(s_waves):
        nul = sbkr_raw.index(b"\x00", pos)
        wpath = sbkr_raw[pos:nul].decode("ascii")
        meta = sbkr_raw[nul + 1 : nul + 1 + 80]
        pos = nul + 1 + 80
        assert len(meta) == 80
        assert struct.unpack_from("<I", meta, 0)[0] == EXT_ADPCM
        assert wpath in adpcm_paths, f"SBKR wave path {wpath!r} missing from ARC"
        rk, kmin, kmax = meta[0x4B], meta[0x4C], meta[0x4D]
        assert rk == kmin == kmax == i + 1
        sbkr_by_key[(cat_id, rk)] = wpath
    assert pos == len(sbkr_raw), f"SBKR EOF mismatch: {pos} != {len(sbkr_raw)}"

    # Validate SRQR v5 (including uint32 bank-string pointer table verified at 0xb67b44)
    q_magic, q_ver, q_cnt = struct.unpack_from("<4sII", srqr_raw, 0)
    q_hdr = struct.unpack_from("<10I", srqr_raw, 12)
    str_off = q_hdr[5]
    end_offs = q_hdr[6:10]
    assert q_magic == b"SRQR" and q_ver == 5 and q_cnt == len(EVENT_SPECS)
    assert q_hdr[4] == SRQR_VERSION_TAG
    assert str_off == SRQR_HEADER_SIZE + q_cnt * SRQR_RECORD_SIZE
    assert all(eo == len(srqr_raw) for eo in end_offs)
    assert len(srqr_raw) % 4 == 0

    # Pointer table check matching main_text+0xb67b44..0xb67b58
    bank_str_ptr = struct.unpack_from("<I", srqr_raw, str_off)[0]
    assert bank_str_ptr == str_off + 4
    bank_str = srqr_raw[bank_str_ptr:].split(b"\x00", 1)[0].decode("ascii")
    assert bank_str == sbkr_name, f"SRQR bank_str {bank_str!r} != SBKR {sbkr_name!r}"

    for i in range(q_cnt):
        o = SRQR_HEADER_SIZE + i * SRQR_RECORD_SIZE
        req_id = struct.unpack_from("<H", srqr_raw, o)[0]
        key = srqr_raw[o + 2]
        vel = srqr_raw[o + 3]
        act = struct.unpack_from("<I", srqr_raw, o + 8)[0]
        chain = struct.unpack_from("<H", srqr_raw, o + 0x1C)[0]
        cid = struct.unpack_from("<H", srqr_raw, o + 0x1E)[0]
        bank_idx = struct.unpack_from("<i", srqr_raw, o + 0x54)[0]
        assert req_id == i and key == i + 1 and vel == 0x7F and act == 1 and chain == 0xFFFF and cid == 1 and bank_idx == 0
        assert (cid, key) in sbkr_by_key

    print(
        f"[VERIFY OK] {arc_path}: {len(data)} B, {cnt} entries "
        f"({s_waves} ADPCM + 1 SBKR + 1 SRQR), 100% path & slot resolution verified."
    )


def main():
    ap = argparse.ArgumentParser(description="Build MHGU_World_DualBlades native audio ARC.")
    ap.add_argument("--extract", action="store_true", help="Re-extract .nbnk -> .wem -> .wav before building.")
    ap.add_argument("--nbnk-dir", default=DEFAULT_NBNK_DIR)
    ap.add_argument("--audio-dir", default=DEFAULT_AUDIO_DIR)
    ap.add_argument("--vgmstream", default=DEFAULT_VGMSTREAM)
    ap.add_argument("--out", default=DEFAULT_OUT_ARC)
    args = ap.parse_args()

    if args.extract:
        extract_nbnk_to_wav(args.nbnk_dir, args.audio_dir, args.vgmstream)

    arc_entries = []
    sbkr_items = []
    srqr_items = []

    print(f"[BUILD] Encoding {len(EVENT_SPECS)} curated MHW Dual Blades SFX clips...")
    print(f"  {'ID':>2s} {'Slot':>4s} {'Event':16s} {'Source':33s} {'Dur':>6s} {'RawB':>7s} {'SNR_dB':>7s}")
    for req_id, ev_name, rel_wav, target_peak, sbkr_vol, max_dur_s, trim_l, trim_t, _note in EVENT_SPECS:
        wav_path = os.path.join(args.audio_dir, rel_wav)
        if not os.path.isfile(wav_path):
            raise FileNotFoundError(f"Missing source WAV: {wav_path}")

        pcm = load_and_normalize_wav(
            wav_path,
            target_peak=target_peak,
            max_dur_s=max_dur_s,
            trim_lead=trim_l,
            trim_tail=trim_t,
            target_sr=48000,
        )
        adpcm_raw = encode_r_sound_source_adpcm(pcm, 48000)

        # Round-trip DSPADPCM SNR check
        dec_pcm, dec_sr, _ = decode_r_sound_source_adpcm(adpcm_raw)
        assert dec_sr == 48000 and len(dec_pcm) == len(pcm)
        sig_e = sum(float(s) * float(s) for s in pcm) + 1e-9
        err_e = sum(float(a - b) * float(a - b) for a, b in zip(pcm, dec_pcm)) + 1e-9
        snr_db = 10.0 * math.log10(sig_e / err_e)
        assert snr_db >= 18.0, f"Low ADPCM SNR ({snr_db:.1f} dB) on {ev_name}"

        slot = req_id + 1
        wave_path = f"{WAVE_PREFIX}{req_id:02d}"
        arc_entries.append((wave_path, EXT_ADPCM, adpcm_raw))
        sbkr_items.append((slot, wave_path, sbkr_vol))
        srqr_items.append((req_id, slot))

        print(
            f"  {req_id:2d} {slot:4d} {ev_name:16s} {rel_wav:33s} "
            f"{len(pcm)/48000.0:5.3f}s {len(adpcm_raw):7d} {snr_db:7.2f}"
        )

    sbkr_raw = build_sbkr(sbkr_items)
    srqr_raw = build_srqr(BANK_PATH, srqr_items)
    arc_entries.append((BANK_PATH, EXT_SBKR, sbkr_raw))
    arc_entries.append((BANK_PATH, EXT_SRQR, srqr_raw))

    arc_bytes = build_arc_v17(arc_entries)
    os.makedirs(os.path.dirname(args.out), exist_ok=True)
    with open(args.out, "wb") as f:
        f.write(arc_bytes)

    print(f"[WRITE] {args.out} ({len(arc_bytes)} bytes, SBKR={len(sbkr_raw)} B, SRQR={len(srqr_raw)} B)")
    verify_arc_strict(args.out)


if __name__ == "__main__":
    main()
