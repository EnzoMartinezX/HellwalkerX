#!/usr/bin/env python3
"""Local runtime generator for Hellwalker v3.0 'Purga' difficulty skull artwork.

Keeps zero copyrighted game textures in the repository: reads the user's own
local Steam installation of DOOM: The Dark Ages (base/common.resources +
base/gameresources_*.streamdb), extracts BOTH Ultra-Nightmare skull textures:
  1) difficulty_t5_v2_base.png (3840x2160 stone skull with warm eye/nose glow)
  2) difficulty_t5_v2_eyes.png (1846x1736 additive eyes/nose glow overlay)
recolors ONLY the glowing eyes, forehead third eye, and nasal cavity into pure
saturated incandescent electric blue (leaving the carved grey stone untouched),
and writes a local virtual Atlan mod package under:
  %LOCALAPPDATA%\\DOOMTheDarkAges\\SurvivalShield\\purga-art\\HellwalkerPurgaArt\\
"""

import argparse
import ctypes
import glob
import json
import os
import re
import struct
import sys

GENERATOR_VERSION = 5

VANILLA_BASE_ASSET = "textures/ui/menus/difficulty_t5_v2_base.png$bc7$streamed$mtlkind=ui"
VANILLA_EYES_ASSET = "textures/ui/menus/difficulty_t5_v2_eyes.png$bc7$streamed$mtlkind=ui"

BLUE_FIRE_STEMS = (
    "on_fire_start_l",
    "on_fire_fully_torso_s",
    "on_fire_fully_torso_l",
    "on_fire_fully_torso_stupid_huge",
    "on_fire_fully_head_s",
    "on_fire_fully_head_l",
    "on_fire_fully_legs_s",
    "on_fire_fully_legs_l",
    "on_fire_embers_s",
    "on_fire_boom",
    "on_fire_warmup_torso_s",
    "on_fire_warmup_head_s",
    "on_fire_warmup_legs_s",
    "on_fire_embers_warmup_s",
)

OUTPUT_BASE_ALIAS_KEY = "image/textures/ui/menus/difficulty_purga_base.png"
OUTPUT_BASE_ASSET_NAME = "image/textures/ui/menus/difficulty_purga_base.png$bc7$streamed$mtlkind=ui"

OUTPUT_EYES_ALIAS_KEY = "image/textures/ui/menus/difficulty_purga_eyes.png"
OUTPUT_EYES_ASSET_NAME = "image/textures/ui/menus/difficulty_purga_eyes.png$bc7$streamed$mtlkind=ui"


def load_oodle(tools_dir: str, game_dir: str):
    candidates = [
        os.path.join(tools_dir, "oo2core_9_win64.dll"),
        os.path.join(game_dir, "oo2core_9_win64.dll"),
    ]
    for path in candidates:
        if os.path.isfile(path):
            oo2 = ctypes.CDLL(path)
            oo2.OodleLZ_Decompress.argtypes = [
                ctypes.c_void_p, ctypes.c_ssize_t, ctypes.c_void_p, ctypes.c_ssize_t,
                ctypes.c_int, ctypes.c_int, ctypes.c_int, ctypes.c_void_p,
                ctypes.c_ssize_t, ctypes.c_void_p, ctypes.c_void_p, ctypes.c_void_p,
                ctypes.c_ssize_t, ctypes.c_int,
            ]
            oo2.OodleLZ_Decompress.restype = ctypes.c_ssize_t
            return oo2
    return None


def decompress_oodle(oo2, comp: bytes, uncomp_sz: int) -> bytes | None:
    if len(comp) == uncomp_sz:
        return comp
    if oo2 is None:
        return None
    buf = ctypes.create_string_buffer(uncomp_sz)
    dec = oo2.OodleLZ_Decompress(
        comp, len(comp), buf, uncomp_sz, 0, 0, 0, None, 0, None, None, None, 0, 3
    )
    if dec != uncomp_sz:
        return None
    return buf.raw


def read_vanilla_bims(common_res_path: str, asset_names: set[str], oo2) -> dict[str, bytes]:
    result: dict[str, bytes] = {}
    with open(common_res_path, "rb") as f:
        hdr = f.read(0x80)
        if len(hdr) < 0x70 or hdr[:4] != b"IDCL":
            return result
        num_files, _num_deps, num_dep_idx, num_str_idx = struct.unpack_from("<4I", hdr, 0x20)
        u64 = struct.unpack_from("<16Q", hdr, 0)
        str_size = u64[7]
        str_off = u64[8]
        entries_off = u64[10]
        str_idx_off = u64[12] + num_dep_idx * 4
        entry_sz = (str_off - entries_off) // num_files

        f.seek(str_off)
        num_strs = struct.unpack("<Q", f.read(8))[0]
        str_offsets = struct.unpack(f"<{num_strs}Q", f.read(8 * num_strs))
        str_blob = f.read(str_size - 8 - 8 * num_strs)

        f.seek(str_idx_off)
        str_indices = struct.unpack(f"<{num_str_idx}Q", f.read(8 * num_str_idx))

        f.seek(entries_off)
        entries = f.read(entry_sz * num_files)

        for i in range(num_files):
            vals = struct.unpack_from("<18Q", entries, i * entry_sz)
            si = vals[4] if vals[4] + 1 < len(str_indices) else i * 2
            name_off = str_offsets[str_indices[si + 1]]
            name_end = str_blob.find(b"\x00", name_off)
            name = str_blob[name_off:name_end].decode("utf-8", "replace")
            if name in asset_names:
                data_off, comp_sz, uncomp_sz = vals[7], vals[8], vals[9]
                f.seek(data_off)
                raw = f.read(comp_sz)
                dec = decompress_oodle(oo2, raw, uncomp_sz)
                if dec is not None:
                    result[name] = dec
                if len(result) == len(asset_names):
                    break
    return result


def parse_bim_mip0(bim: bytes):
    """Parse BIM\\x1a header to get (width, height, mip0_w, mip0_h, uncomp_sz, comp_sz)."""
    if len(bim) < 0x64 or bim[:3] != b"BIM":
        return None
    width, height = struct.unpack_from("<II", bim, 0x0C)
    mip0_w, mip0_h, _depth, uncomp_sz, _flag, comp_sz = struct.unpack_from("<6I", bim, 0x48)
    if mip0_w == 0 or mip0_h == 0 or uncomp_sz == 0 or comp_sz == 0:
        return None
    return width, height, mip0_w, mip0_h, uncomp_sz, comp_sz


def extract_mip0_from_streamdb(base_dir: str, comp_sz: int, uncomp_sz: int, oo2) -> bytes | None:
    candidates = []
    fast = os.path.join(base_dir, "gameresources_0_1_1.streamdb")
    if os.path.isfile(fast):
        candidates.append(fast)
    for p in sorted(glob.glob(os.path.join(base_dir, "gameresources_*.streamdb"))):
        if p not in candidates:
            candidates.append(p)

    for sdb in candidates:
        with open(sdb, "rb") as sf:
            sh = sf.read(32)
            if len(sh) < 32:
                continue
            _magic, _hdr_len, _pad, count_flags = struct.unpack("<QQQQ", sh)
            count = count_flags & 0xFFFFFFFF
            idx_blob = sf.read(count * 16)
            for k in range(count):
                _h, off_sh, sz = struct.unpack_from("<QII", idx_blob, k * 16)
                if sz == comp_sz:
                    sf.seek(off_sh << 4)
                    raw = sf.read(sz)
                    dec = decompress_oodle(oo2, raw, uncomp_sz)
                    if dec is not None and len(dec) == uncomp_sz:
                        return dec
    return None


def decode_bc7_rgba(bc7_raw: bytes, mip_w: int, mip_h: int):
    import numpy as np
    import texture2ddecoder

    pad_w = ((mip_w + 3) // 4) * 4
    pad_h = ((mip_h + 3) // 4) * 4
    bgra = texture2ddecoder.decode_bc7(bc7_raw, pad_w, pad_h)
    arr = np.frombuffer(bgra, dtype=np.uint8).reshape((pad_h, pad_w, 4))[:mip_h, :mip_w, :]
    return arr[:, :, [2, 1, 0, 3]].copy()


def recolor_base_skull_to_electric_blue(base_rgba):
    """Recolor ONLY the glowing eyes, forehead eye, and nasal cavity on the
    3840x2160 skull base texture to pure electric blue; grey stone stays intact."""
    import numpy as np

    bf = base_rgba.astype(np.float32) / 255.0
    r, g, b, a = bf[:, :, 0], bf[:, :, 1], bf[:, :, 2], bf[:, :, 3]
    h, w = r.shape

    yy, xx = np.mgrid[0:h, 0:w].astype(np.float32)
    nx, ny = xx / w, yy / h

    # Spatial mask centered on the skull's face (forehead third eye, left/right eyes,
    # nasal cavity, and inner socket bounce light) so background stone is untouched.
    face_mask = np.clip(
        1.0 - (((nx - 0.635) / 0.16) ** 4 + ((ny - 0.56) / 0.30) ** 4), 0.0, 1.0
    )

    warm = np.clip((r - b) / 0.12, 0.0, 1.0)
    lum = 0.299 * r + 0.587 * g + 0.114 * b

    # Bright white-gold overexposed eye/nose centers inside the skull face
    eye_spots = (
        np.exp(-(((nx - 0.633) / 0.032) ** 2 + ((ny - 0.390) / 0.068) ** 2) * 1.4) +
        np.exp(-(((nx - 0.574) / 0.030) ** 2 + ((ny - 0.515) / 0.022) ** 2) * 1.4) +
        np.exp(-(((nx - 0.684) / 0.028) ** 2 + ((ny - 0.517) / 0.022) ** 2) * 1.4) +
        np.exp(-(((nx - 0.625) / 0.032) ** 2 + ((ny - 0.695) / 0.085) ** 2) * 1.2)
    )
    hot_eye_mask = np.clip(eye_spots * np.clip((lum - 0.35) / 0.35, 0.0, 1.0), 0.0, 1.0)
    blend = np.clip(np.maximum(warm * face_mask, hot_eye_mask), 0.0, 1.0)

    intensity = np.maximum(r, np.maximum(g, b))
    tb = np.clip((intensity ** 0.75) * 1.18, 0.0, 1.0)
    tg = np.clip((intensity ** 1.35) * 0.72, 0.0, 1.0)
    tr = np.clip((intensity ** 2.80) * 0.32, 0.0, 1.0)

    out_r = r * (1.0 - blend) + tr * blend
    out_g = g * (1.0 - blend) + tg * blend
    out_b = b * (1.0 - blend) + tb * blend
    return np.clip(np.stack([out_r, out_g, out_b, a], axis=-1) * 255.0, 0, 255).astype(np.uint8)


def recolor_eyes_overlay_to_electric_blue(eyes_rgba):
    """Recolor the additive glow overlay to deep saturated electric blue so
    additive blending over difficulty_purga_base.png stays vivid blue (not white)."""
    import numpy as np

    ef = eyes_rgba.astype(np.float32) / 255.0
    r, g, b, a = ef[:, :, 0], ef[:, :, 1], ef[:, :, 2], ef[:, :, 3]
    heat = np.maximum(r, np.maximum(g, b))

    nb = np.clip(heat * 1.15, 0.0, 1.0)
    ng = np.clip((heat ** 1.55) * 0.52, 0.0, 1.0)
    nr = np.clip((heat ** 3.20) * 0.16, 0.0, 1.0)
    return np.clip(np.stack([nr, ng, nb, a], axis=-1) * 255.0, 0, 255).astype(np.uint8)


def generate_procedural_eyes_fallback(width: int = 1846, height: int = 1736):
    import numpy as np

    yy, xx = np.mgrid[0:height, 0:width].astype(np.float32)
    glow = np.zeros((height, width), dtype=np.float32)
    spots = [
        (0.495, 0.355, 0.032, 0.072, 1.00),
        (0.398, 0.542, 0.046, 0.024, 0.96),
        (0.588, 0.544, 0.046, 0.024, 0.96),
        (0.488, 0.725, 0.042, 0.088, 0.65),
    ]
    for cx, cy, rx, ry, power in spots:
        dx = (xx / width - cx) / rx
        dy = (yy / height - cy) / ry
        d2 = dx * dx + dy * dy
        glow += power * np.exp(-d2 * 1.8) + (power * 0.35) * np.exp(-d2 * 0.28)

    heat = np.clip(glow, 0.0, 1.0)
    nb = np.clip(heat * 1.15, 0.0, 1.0)
    ng = np.clip((heat ** 1.55) * 0.52, 0.0, 1.0)
    nr = np.clip((heat ** 3.20) * 0.16, 0.0, 1.0)
    alpha = np.clip(heat * 1.25, 0.0, 1.0)
    return np.clip(np.stack([nr, ng, nb, alpha], axis=-1) * 255.0, 0, 255).astype(np.uint8)


def recolor_particle_decl_to_blue_fire(decl_text: str) -> tuple[str, int]:
    """Recolor warm orange/red fire, glow, ember, and embedded light initialColor
    blocks in a vanilla on_fire_*.decl into pure incandescent electric blue while
    keeping smoke and helper stages untouched."""
    replaced = 0

    def repl(match: re.Match) -> str:
        nonlocal replaced
        indent = match.group(1)
        body = match.group(2)
        r_m = re.search(r"\br\s*=\s*([0-9eE.+\-]+)\s*;", body)
        g_m = re.search(r"\bg\s*=\s*([0-9eE.+\-]+)\s*;", body)
        b_m = re.search(r"\bb\s*=\s*([0-9eE.+\-]+)\s*;", body)
        r_val = float(r_m.group(1)) if r_m else 1.0
        g_val = float(g_m.group(1)) if g_m else 1.0
        b_val = float(b_m.group(1)) if b_m else 1.0

        # Only recolor warm fire/ember/light colors; leave neutral gray smoke & helpers untouched.
        if not (r_val > 0.70 and b_val < 0.35 and (r_val - b_val) > 0.45):
            return match.group(0)

        replaced += 1
        inner = indent + "\t"
        if g_val < 0.30:
            # Electric cyan-blue embers / sparks
            nr, ng, nb = "0.08", "0.56", "1"
        else:
            # Deep incandescent electric blue flames, glows, and embedded fire lights
            nr, ng, nb = "0.02", "0.44", "1"
        return (
            f"{indent}initialColor = {{\n"
            f"{inner}r = {nr};\n"
            f"{inner}g = {ng};\n"
            f"{inner}b = {nb};\n"
            f"{indent}}}"
        )

    out = re.sub(r"([ \t]*)initialColor\s*=\s*\{([^{}]*)\}", repl, decl_text)
    return out, replaced


def generate_blue_fire_decls(base_dir: str, out_mod_dir: str, oo2) -> int:
    """Extract vanilla on_fire_*.decl from local game archives (patch2 -> patch1 -> base)
    and write Hellwalker-exclusive electric-blue clones into the virtual Atlan mod."""
    wanted = {
        f"generated/decls/particle/character/generic/{stem}.decl": stem
        for stem in BLUE_FIRE_STEMS
    }
    raw_by_stem: dict[str, str] = {}
    for res_name in ("common_patch2.resources", "common_patch1.resources", "common.resources"):
        rp = os.path.join(base_dir, res_name)
        if not os.path.isfile(rp):
            continue
        remaining = {k for k, stem in wanted.items() if stem not in raw_by_stem}
        if not remaining:
            break
        fetched = read_vanilla_bims(rp, remaining, oo2)
        for asset_path, raw_bytes in fetched.items():
            raw_by_stem[wanted[asset_path]] = raw_bytes.decode("utf-8", "replace")

    out_dir = os.path.join(out_mod_dir, "decls", "particle", "character", "generic")
    os.makedirs(out_dir, exist_ok=True)
    written = 0
    for stem in BLUE_FIRE_STEMS:
        src = raw_by_stem.get(stem)
        if not src:
            continue
        blue_txt, count = recolor_particle_decl_to_blue_fire(src)
        if count <= 0 or blue_txt.count("{") != blue_txt.count("}"):
            continue
        blue_stem = stem.replace("on_fire_", "hellwalker_blue_fire_", 1)
        out_path = os.path.join(out_dir, f"{blue_stem}.decl")
        with open(out_path, "w", encoding="utf-8", newline="\n") as f:
            f.write(blue_txt)
        written += 1
    return written


def write_mod_package(out_mod_dir: str, base_img, eyes_img, source_mode: str, stamp_info: dict):
    from PIL import Image

    img_dir = os.path.join(out_mod_dir, "image", "textures", "ui", "menus")
    os.makedirs(img_dir, exist_ok=True)

    aliases = []
    if base_img is not None:
        base_png = os.path.join(img_dir, "difficulty_purga_base.png")
        Image.fromarray(base_img, mode="RGBA").save(base_png, format="PNG")
        aliases.append(f'    "{OUTPUT_BASE_ALIAS_KEY}" = "{OUTPUT_BASE_ASSET_NAME}"')
    else:
        stale_base = os.path.join(img_dir, "difficulty_purga_base.png")
        if os.path.isfile(stale_base):
            try:
                os.remove(stale_base)
            except OSError:
                pass

    eyes_png = os.path.join(img_dir, "difficulty_purga_eyes.png")
    Image.fromarray(eyes_img, mode="RGBA").save(eyes_png, format="PNG")
    aliases.append(f'    "{OUTPUT_EYES_ALIAS_KEY}" = "{OUTPUT_EYES_ASSET_NAME}"')

    manifest_path = os.path.join(out_mod_dir, "darkagesmod.txt")
    manifest = (
        "modinfo = {\n"
        '    name = "HellwalkerPurgaArt"\n'
        '    game = "Doom The Dark Ages"\n'
        '    author = "HellwalkerX"\n'
        '    description = "Locally generated electric-blue skull artwork for Purga difficulty"\n'
        '    version = "3.0"\n'
        "    loadPriority = 2\n"
        "    requiredVersion = 1\n"
        "}\n"
        "aliasing = {\n"
        + "\n".join(aliases)
        + "\n}\n"
    )
    with open(manifest_path, "w", encoding="ascii", newline="\n") as f:
        f.write(manifest)

    stamp_info["sourceMode"] = source_mode
    legacy_stamp = os.path.join(out_mod_dir, "purga_art_stamp.json")
    if os.path.isfile(legacy_stamp):
        try:
            os.remove(legacy_stamp)
        except OSError:
            pass
    stamp_path = os.path.join(os.path.dirname(os.path.abspath(out_mod_dir)), "purga_art_stamp.json")
    with open(stamp_path, "w", encoding="utf-8", newline="\n") as f:
        json.dump(stamp_info, f, indent=2)


def main() -> int:
    parser = argparse.ArgumentParser(description="Generate local Purga electric-blue skull textures.")
    parser.add_argument("--game-dir", required=True, help="Path to DOOMTheDarkAges root directory")
    parser.add_argument("--tools-dir", required=True, help="Path to SurvivalShield tools directory")
    parser.add_argument("--out-dir", required=True, help="Output virtual mod directory under AppData")
    parser.add_argument("--force", action="store_true", help="Force regeneration even if cached")
    args = parser.parse_args()

    base_dir = os.path.join(args.game_dir, "base")
    common_res = os.path.join(base_dir, "common.resources")
    if not os.path.isfile(common_res):
        print(f"[purga-art] ERROR: common.resources not found at '{common_res}'", file=sys.stderr)
        return 1

    common_stat = os.stat(common_res)
    patch2_res = os.path.join(base_dir, "common_patch2.resources")
    patch2_size = os.stat(patch2_res).st_size if os.path.isfile(patch2_res) else 0
    expected_stamp = {
        "generatorVersion": GENERATOR_VERSION,
        "outputBaseAsset": OUTPUT_BASE_ASSET_NAME,
        "outputEyesAsset": OUTPUT_EYES_ASSET_NAME,
        "blueFireDeclCount": len(BLUE_FIRE_STEMS),
        "commonResSize": common_stat.st_size,
        "commonResMtime": int(common_stat.st_mtime),
        "patch2ResSize": patch2_size,
    }

    stamp_path = os.path.join(os.path.dirname(os.path.abspath(args.out_dir)), "purga_art_stamp.json")
    base_png = os.path.join(args.out_dir, "image", "textures", "ui", "menus", "difficulty_purga_base.png")
    eyes_png = os.path.join(args.out_dir, "image", "textures", "ui", "menus", "difficulty_purga_eyes.png")
    sample_blue_fire = os.path.join(
        args.out_dir, "decls", "particle", "character", "generic", "hellwalker_blue_fire_fully_torso_s.decl"
    )
    manifest_path = os.path.join(args.out_dir, "darkagesmod.txt")
    if (
        (not args.force)
        and os.path.isfile(stamp_path)
        and os.path.isfile(base_png)
        and os.path.isfile(eyes_png)
        and os.path.isfile(sample_blue_fire)
        and os.path.isfile(manifest_path)
    ):
        try:
            with open(stamp_path, "r", encoding="utf-8") as f:
                cur = json.load(f)
            if all(cur.get(k) == v for k, v in expected_stamp.items()):
                print(f"[purga-art] Cache HIT ({cur.get('sourceMode', 'unknown')})")
                return 0
        except Exception:
            pass

    purga_base_u8 = None
    purga_eyes_u8 = None
    source_mode = "procedural_fallback"
    oo2 = None

    try:
        oo2 = load_oodle(args.tools_dir, args.game_dir)
        bims = read_vanilla_bims(common_res, {VANILLA_BASE_ASSET, VANILLA_EYES_ASSET}, oo2)

        if VANILLA_BASE_ASSET in bims:
            parsed = parse_bim_mip0(bims[VANILLA_BASE_ASSET])
            if parsed is not None:
                _w, _h, mw, mh, uncomp_sz, comp_sz = parsed
                raw = extract_mip0_from_streamdb(base_dir, comp_sz, uncomp_sz, oo2)
                if raw is not None:
                    purga_base_u8 = recolor_base_skull_to_electric_blue(decode_bc7_rgba(raw, mw, mh))

        if VANILLA_EYES_ASSET in bims:
            parsed = parse_bim_mip0(bims[VANILLA_EYES_ASSET])
            if parsed is not None:
                _w, _h, mw, mh, uncomp_sz, comp_sz = parsed
                raw = extract_mip0_from_streamdb(base_dir, comp_sz, uncomp_sz, oo2)
                if raw is not None:
                    purga_eyes_u8 = recolor_eyes_overlay_to_electric_blue(decode_bc7_rgba(raw, mw, mh))

        if purga_base_u8 is not None and purga_eyes_u8 is not None:
            source_mode = "bc7_dual_layer_electric_blue_3840x2160+1846x1736"
        elif purga_eyes_u8 is not None:
            source_mode = "bc7_eyes_only_electric_blue"
    except Exception as exc:
        print(f"[purga-art] Nota: fallback procedural ({exc})")

    if purga_eyes_u8 is None:
        purga_eyes_u8 = generate_procedural_eyes_fallback()

    blue_fire_written = 0
    try:
        blue_fire_written = generate_blue_fire_decls(base_dir, args.out_dir, oo2)
    except Exception as exc:
        print(f"[purga-art] Nota: blue fire decls fallaron ({exc})")
    expected_stamp["blueFireDeclCount"] = blue_fire_written

    write_mod_package(args.out_dir, purga_base_u8, purga_eyes_u8, source_mode, expected_stamp)
    print(f"[purga-art] Generado ({source_mode}, blue_fire_decls={blue_fire_written}): {args.out_dir}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
