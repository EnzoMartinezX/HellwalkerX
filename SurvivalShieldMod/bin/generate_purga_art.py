#!/usr/bin/env python3
"""Local runtime generator for Hellwalker v4.0 'Purga' & 'Juicio Final' art, skins, and UI decl patches.

Keeps zero copyrighted game textures, UI blocks, or binaries in the repository: reads ONLY
the player's local install of DOOM: The Dark Ages (base/common*.resources in packagemapspec.json
precedence order, base/warehouse.resources, and base/*.streamdb) at launch time, synthesizes:
  1) difficulty_purga_base.png / difficulty_purga_eyes.png (electric-blue Purga skull)
  2) difficulty_juicio_final_base.png / difficulty_juicio_final_eyes.png (half Purga blue /
     half Ultra-Nightmare red skull with electric-violet center fusion on the forehead eye)
  3) Hellwalker & Hellwalker Dorado Slayer + Shield Saw textures & virtual material2 decls
  4) Hellwalker-exclusive electric-blue fire particle decls (hellwalker_blue_fire_*.decl)
  5) Dynamically patched UI decls (main_menu, mainmenu_extras, mainmenu_campaign_saveslots,
     campaign_difficulty_presets_shape)
     and toggleable SkipIntro logo decls (menu_bethesda_logo, menu_id_logo)

Writes everything into local virtual Atlan mod packages under:
  %LOCALAPPDATA%\\DOOMTheDarkAges\\SurvivalShield\\purga-art\\HellwalkerPurgaArt\\
  %LOCALAPPDATA%\\DOOMTheDarkAges\\SurvivalShield\\purga-art\\HellwalkerSkipIntro\\
"""

import argparse
import ctypes
import glob
import json
import math
import os
import random
import re
import shutil
import struct
import sys

GENERATOR_VERSION = 13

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
    "on_fire_limb_xs",
    "on_fire_limb_s",
)

PURGA_BASE_REL = "image/textures/ui/menus/difficulty_purga_base.png"
PURGA_EYES_REL = "image/textures/ui/menus/difficulty_purga_eyes.png"
JUICIO_BASE_REL = "image/textures/ui/menus/difficulty_juicio_final_base.png"
JUICIO_EYES_REL = "image/textures/ui/menus/difficulty_juicio_final_eyes.png"

SHIELD_HW_REL = "image/models/customization/weapons/shield/hellwalker/shield_a_hellwalker.png"
SHIELD_HW_GOLD_REL = "image/models/customization/weapons/shield/hellwalker_gold/shield_a_hellwalker_gold.png"
SHIELD_HW_E_REL = "image/models/customization/weapons/shield/hellwalker/shield_a_hellwalker_e.png"

VANILLA_SKIN_BIMS = {
    "shield_a": "art/weapons/shield/shield_a.tga$streamed$mtlkind=albedo",
    "shield_a_e": "art/weapons/shield/shield_a_e.tga$bc1srgb$streamed$mtlkind=bloommask",
    "set_a_shield": "models/customization/weapons/shield/set_a/shield_a_set_a.tga$streamed$mtlkind=albedo",
    "torso_1001": "models/characters/doomslayer/1001/doomslayer_torso_1001.tga$streamed$mtlkind=albedo",
    "torso_1002_e": "models/characters/doomslayer/1002/doomslayer_torso_1002_e.tga$bc1srgb$streamed$mtlkind=bloommask",
    "torso_1002_ao": "models/characters/doomslayer/1002/doomslayer_torso_1002_ao.tga$streamed$mtlkind=ao",
    "torso_1004": "models/characters/doomslayer/1004/doomslayer_torso_1004.tga$streamed$mtlkind=albedo",
    "torso_1004_e": "models/characters/doomslayer/1004/doomslayer_torso_1004_e.tga$bc1srgb$streamed$mtlkind=bloommask",
    "torso_1005_e": "models/characters/doomslayer/1005/doomslayer_torso_1005_e.tga$bc1srgb$streamed$mtlkind=bloommask",
    "torso_1006_ao": "models/characters/doomslayer/1006/doomslayer_torso_1006_ao.tga$streamed$mtlkind=ao",
    "arms_1011_e": "models/characters/doomslayer/1011/doomslayer_arms_legs_1011_e.tga$bc1srgb$streamed$mtlkind=bloommask",
    "arms_1011_ao": "models/characters/doomslayer/1011/doomslayer_arms_legs_1011_ao.tga$streamed$mtlkind=ao",
    "arms_1012_e": "models/characters/doomslayer/1012/doomslayer_arms_legs_1012_e.tga$bc1srgb$streamed$mtlkind=bloommask",
    "arms_1012_ao": "models/characters/doomslayer/1012/doomslayer_arms_legs_1012_ao.tga$streamed$mtlkind=ao",
    "arms_1015_ao": "models/characters/doomslayer/1015/doomslayer_arms_legs_1015_ao.tga$streamed$mtlkind=ao",
    "arms_1016_ao": "models/characters/doomslayer/1016/doomslayer_arms_legs_1016_ao.tga$streamed$mtlkind=ao",
    "glass_1031_g": "models/characters/doomslayer/1031/doomslayer_glass_1031_g.tga$bc4$streamed",
    "glass_1031_s": "models/characters/doomslayer/1031/doomslayer_glass_1031_s.tga$bc1srgb$streamed",
    "glass_1031_n": "models/characters/doomslayer/1031/doomslayer_glass_1031_n.tga$bc5$streamed",
}

WAREHOUSE_SKIN_BIMS = {
    "set_a_1001": "models/customization/characters/doomslayer/set_a/1001/doomslayer_set_a_torso_1001.tga$streamed$mtlkind=albedo",
    "set_a_1004": "models/customization/characters/doomslayer/set_a/1004/doomslayer_set_a_torso_1004.tga$streamed$mtlkind=albedo",
    "shield_set_t_e": "models/customization/weapons/shield/set_t/shield_a_set_t_e.tga$bc1srgb$streamed$mtlkind=bloommask",
    "set_s_glass_1031": "models/customization/characters/doomslayer/set_s/1031/doomslayer_set_s_glass_1031.tga$bc7srgb$streamed",
}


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
    if not asset_names or not os.path.isfile(common_res_path):
        return result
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


def parse_bim_mips(bim: bytes) -> list[tuple[int, int, int, int]]:
    """Parse Update 5 BIM\\x1a multi-mip records (36-byte stride from 0x48).

    Returns list of (mip_w, mip_h, uncomp_sz, comp_sz).
    """
    if len(bim) < 0x64 or bim[:3] != b"BIM":
        return []
    n_mips = struct.unpack_from("<I", bim, 0x18)[0]
    if n_mips <= 0 or n_mips > 16:
        n_mips = 1
    out: list[tuple[int, int, int, int]] = []
    for m in range(n_mips):
        off = 0x48 + m * 36
        if off + 24 > len(bim):
            break
        mw, mh, _depth, uncomp_sz, _flag, comp_sz = struct.unpack_from("<6I", bim, off)
        if mw > 0 and mh > 0 and uncomp_sz > 0 and comp_sz > 0:
            out.append((mw, mh, uncomp_sz, comp_sz))
    return out


class StreamDbIndex:
    """In-memory size index across all base/*.streamdb archives (built once per run)."""

    def __init__(self, base_dir: str):
        self.by_size: dict[int, list[tuple[str, int]]] = {}
        candidates: list[str] = []
        fast = os.path.join(base_dir, "gameresources_0_1_1.streamdb")
        if os.path.isfile(fast):
            candidates.append(fast)
        for p in sorted(glob.glob(os.path.join(base_dir, "*.streamdb"))):
            if p not in candidates:
                candidates.append(p)

        for sdb in candidates:
            try:
                with open(sdb, "rb") as sf:
                    sh = sf.read(32)
                    if len(sh) < 32:
                        continue
                    _magic, _hdr_len, _pad, count_flags = struct.unpack("<QQQQ", sh)
                    count = count_flags & 0xFFFFFFFF
                    idx_blob = sf.read(count * 16)
                    for k in range(count):
                        _h, off_sh, sz = struct.unpack_from("<QII", idx_blob, k * 16)
                        if sz > 0:
                            self.by_size.setdefault(sz, []).append((sdb, off_sh << 4))
            except OSError:
                continue

    def extract(self, comp_sz: int, uncomp_sz: int, oo2) -> bytes | None:
        for sdb, offset in self.by_size.get(comp_sz, ()):
            try:
                with open(sdb, "rb") as sf:
                    sf.seek(offset)
                    raw = sf.read(comp_sz)
                dec = decompress_oodle(oo2, raw, uncomp_sz)
                if dec is not None and len(dec) == uncomp_sz:
                    return dec
            except OSError:
                continue
        return None


def decode_bim_rgba(raw: bytes, mip_w: int, mip_h: int, fmt_hint: str | None = None):
    """Decode BC1, BC4, BC5, or BC7 mip payload to RGBA uint8."""
    import numpy as np
    import texture2ddecoder

    pad_w = ((mip_w + 3) // 4) * 4
    pad_h = ((mip_h + 3) // 4) * 4
    blocks = (pad_w // 4) * (pad_h // 4)

    if fmt_hint == "bc4":
        bgra = texture2ddecoder.decode_bc4(raw, pad_w, pad_h)
        arr = np.frombuffer(bgra, dtype=np.uint8).reshape((pad_h, pad_w, 4))[:mip_h, :mip_w, :]
        r = arr[:, :, 2]  # decode_bc4 places the single channel in R (BGRA index 2)
        return np.stack([r, r, r, np.full_like(r, 255)], axis=-1)
    if fmt_hint == "bc5":
        bgra = texture2ddecoder.decode_bc5(raw, pad_w, pad_h)
        arr = np.frombuffer(bgra, dtype=np.uint8).reshape((pad_h, pad_w, 4))[:mip_h, :mip_w, :]
        rg = arr[:, :, [2, 1]].copy()
        nx = rg[:, :, 0].astype(np.float32) / 127.5 - 1.0
        ny = rg[:, :, 1].astype(np.float32) / 127.5 - 1.0
        nz = np.sqrt(np.clip(1.0 - nx * nx - ny * ny, 0.0, 1.0))
        b = np.clip((nz * 0.5 + 0.5) * 255.0, 0.0, 255.0).astype(np.uint8)
        return np.stack([rg[:, :, 0], rg[:, :, 1], b, np.full_like(b, 255)], axis=-1)
    if fmt_hint == "bc1" or (fmt_hint is None and len(raw) == blocks * 8):
        bgra = texture2ddecoder.decode_bc1(raw, pad_w, pad_h)
    else:
        bgra = texture2ddecoder.decode_bc7(raw, pad_w, pad_h)
    arr = np.frombuffer(bgra, dtype=np.uint8).reshape((pad_h, pad_w, 4))[:mip_h, :mip_w, :]
    return arr[:, :, [2, 1, 0, 3]].copy()


def resize_rgba(arr, target_size: int):
    import numpy as np
    from PIL import Image

    if arr.shape[0] == target_size and arr.shape[1] == target_size:
        return arr
    img = Image.fromarray(arr, mode="RGBA").resize((target_size, target_size), Image.LANCZOS)
    return np.array(img, dtype=np.uint8)


def extract_bim_rgba(
    sdb_index: StreamDbIndex,
    bim_bytes: bytes | None,
    oo2,
    prefer_min_dim: int = 512,
    prefer_max_dim: int = 2048,
    target_dim: int | None = None,
    fmt_hint: str | None = None,
):
    if not bim_bytes:
        return None
    mips = parse_bim_mips(bim_bytes)
    if not mips:
        return None

    # Prefer a sharp mid/high mip inside [prefer_min_dim, prefer_max_dim], then fallback.
    ordered = [m for m in mips if prefer_min_dim <= m[0] <= prefer_max_dim]
    for m in mips:
        if m not in ordered:
            ordered.append(m)

    for mw, mh, uncomp_sz, comp_sz in ordered:
        raw = sdb_index.extract(comp_sz, uncomp_sz, oo2)
        if raw is None:
            continue
        arr = decode_bim_rgba(raw, mw, mh, fmt_hint=fmt_hint)
        if target_dim is not None and (arr.shape[0] != target_dim or arr.shape[1] != target_dim):
            arr = resize_rgba(arr, target_dim)
        return arr
    return None


def _edt_1d_sq(f):
    """Exact 1D squared Euclidean distance transform (Felzenszwalb-Huttenlocher) along axis 0."""
    import numpy as np

    n, m = f.shape
    v = np.zeros((n, m), dtype=np.int32)
    z = np.zeros((n + 1, m), dtype=np.float32)
    k = np.zeros(m, dtype=np.int32)
    z[0, :] = -1e18
    z[1, :] = 1e18
    cols = np.arange(m, dtype=np.int32)

    for q in range(1, n):
        fq = f[q, :]
        # Vectorized stack pop across columns
        while True:
            vk = v[k, cols]
            s = ((fq + q * q) - (f[vk, cols] + vk * vk)) / (2.0 * (q - vk))
            pop = (k > 0) & (s <= z[k, cols])
            if not np.any(pop):
                break
            k = np.where(pop, k - 1, k)
        vk = v[k, cols]
        s = ((fq + q * q) - (f[vk, cols] + vk * vk)) / (2.0 * (q - vk))
        k = k + 1
        v[k, cols] = q
        z[k, cols] = s
        z[k + 1, cols] = 1e18

    out = np.empty_like(f)
    k[:] = 0
    for q in range(n):
        while True:
            adv = z[k + 1, cols] < q
            if not np.any(adv):
                break
            k = np.where(adv, k + 1, k)
        vk = v[k, cols]
        d = q - vk
        out[q, :] = d * d + f[vk, cols]
    return out


def compute_inward_distance(mask_bool):
    """Exact 2D Euclidean distance (in pixels) inward from outside mask_bool."""
    import numpy as np

    inf = np.float32(1e12)
    f = np.where(mask_bool, inf, np.float32(0.0))
    d1 = _edt_1d_sq(f)
    d2 = _edt_1d_sq(d1.T).T
    return np.sqrt(np.maximum(d2, 0.0))


def extract_ao_crevices(
    ao_rgba,
    target_size: int = 1024,
    strength: float = 0.85,
    blur_radius: float = 16.0,
    depth_thresh: float = 0.86,
    depth_span: float = 0.48,
    valley_span: float = 0.30,
    region_mask=None,
    min_ao: float = 0.06,
    pre_blur: float = 0.0,
    fine_weight: float = 0.85,
):
    """Extract crisp armor-plate seam crevices from a BC4 AO map without lighting flat dark cloth."""
    import numpy as np
    from PIL import Image, ImageFilter

    if ao_rgba is None:
        return None
    ao_u8 = ao_rgba[:, :, 0]
    if ao_u8.shape[0] != target_size or ao_u8.shape[1] != target_size:
        ao_u8 = np.asarray(
            Image.fromarray(ao_u8, mode="L").resize((target_size, target_size), Image.LANCZOS),
            dtype=np.uint8,
        )
    ao_img = Image.fromarray(ao_u8, mode="L")
    if pre_blur > 0.0:
        ao_img = ao_img.filter(ImageFilter.GaussianBlur(radius=pre_blur))
        ao = np.asarray(ao_img, dtype=np.float32) / 255.0
    else:
        ao = ao_u8.astype(np.float32) / 255.0

    # Local mean via Gaussian blur detects true narrow valleys/seams rather than broad dark fabric.
    local_mean = np.asarray(ao_img.filter(ImageFilter.GaussianBlur(radius=blur_radius)), dtype=np.float32) / 255.0
    valley = np.clip((local_mean - ao) / valley_span, 0.0, 1.0)
    if fine_weight > 0.0:
        local_tight = np.asarray(ao_img.filter(ImageFilter.GaussianBlur(radius=max(3.0, blur_radius * 0.28))), dtype=np.float32) / 255.0
        fine_valley = np.clip((local_tight - ao) / (valley_span * 0.72), 0.0, 1.0)
        valley_comb = np.maximum(valley, fine_valley * fine_weight)
    else:
        valley_comb = valley
    depth = np.clip((depth_thresh - ao) / depth_span, 0.0, 1.0)
    valid = np.clip((ao - min_ao) / 0.08, 0.0, 1.0)

    crevice = (valley_comb ** 0.78) * (depth ** 0.82) * valid
    if region_mask is not None:
        crevice = crevice * region_mask

    # Subtle bloom halo around crisp plate crevices
    c_u8 = np.clip(crevice * 255.0, 0.0, 255.0).astype(np.uint8)
    halo = np.asarray(
        Image.fromarray(c_u8, mode="L").filter(ImageFilter.GaussianBlur(radius=2.6)),
        dtype=np.float32,
    ) / 255.0
    combined = np.clip(np.maximum(crevice, halo * 0.52) * strength, 0.0, 1.0)
    return combined


def generate_visor_1031_textures(sdb_index: StreamDbIndex, cm_by_key: dict, wh_by_key: dict, oo2, size: int = 1024):
    """Generate Option 1 concept-art faithful glossy armored glass visor PBR + contoured HDR bloommask.

    Returns (albedo_rgba, specular_rgba, smoothness_rgba, normal_rgba, bloom_rgba).
    """
    import numpy as np
    from PIL import Image, ImageFilter

    g_rgba = extract_bim_rgba(sdb_index, cm_by_key.get("glass_1031_g"), oo2, 512, 2048, target_dim=size, fmt_hint="bc4")
    s_rgba = extract_bim_rgba(sdb_index, cm_by_key.get("glass_1031_s"), oo2, 512, 2048, target_dim=size, fmt_hint="bc1")
    n_rgba = extract_bim_rgba(sdb_index, cm_by_key.get("glass_1031_n"), oo2, 512, 2048, target_dim=size, fmt_hint="bc5")
    set_s = extract_bim_rgba(sdb_index, wh_by_key.get("set_s_glass_1031"), oo2, 512, 2048, target_dim=size, fmt_hint="bc7")

    yy, xx = np.mgrid[0:size, 0:size].astype(np.float32) / size

    # Exact chest-bulb disc occupies (0.289, 0.290) r~0.248; isolate ONLY the visor boomerang UV island.
    bulb_excl = np.hypot(xx - 0.289, yy - 0.290) < 0.268

    if set_s is not None:
        sf = set_s.astype(np.float32) / 255.0
        island_raw = np.maximum(sf[:, :, 0], np.maximum(sf[:, :, 1], sf[:, :, 2])) > 0.10
        visor_mask = island_raw & (~bulb_excl)
    elif g_rgba is not None:
        gf0 = g_rgba[:, :, 0].astype(np.float32) / 255.0
        visor_mask = (gf0 > 0.72) & (~bulb_excl) & (xx < 0.94) & (yy < 0.94)
    else:
        # Procedural boomerang fallback matching verified 1031 visor UV bounds
        diag = np.abs((xx + yy) - 1.08)
        visor_mask = (diag < 0.16) & (~bulb_excl) & (xx < 0.92) & (yy < 0.92)

    # Smooth clean inward Euclidean distance transform from the exact visor boomerang contour
    dist_in = compute_inward_distance(visor_mask)
    max_d = float(np.percentile(dist_in[visor_mask], 99.5)) if np.any(visor_mask) else (size * 0.08)
    max_d = max(max_d, 16.0)
    d_norm = np.clip(dist_in / max_d, 0.0, 1.0)
    # Soften small jagged stairsteps on contour distance
    d_u8 = np.clip(d_norm * 255.0, 0.0, 255.0).astype(np.uint8)
    d_smooth = np.asarray(
        Image.fromarray(d_u8, mode="L").filter(ImageFilter.GaussianBlur(radius=size * 0.008)),
        dtype=np.float32,
    ) / 255.0
    # Keep a crisp edge taper near the true visor border so outer bevel frames the visor sharply
    edge_bevel = np.clip(d_norm / 0.15, 0.0, 1.0) ** 1.25
    depth_field = d_smooth * (0.28 + 0.72 * edge_bevel)

    # Glass wear/scratch micro-detail from vanilla doomslayer_glass_1031_g
    if g_rgba is not None:
        glass_g = g_rgba[:, :, 0].astype(np.float32) / 255.0
    else:
        glass_g = np.full((size, size), 0.88, dtype=np.float32)

    # Extract subtle fine scratch/wear variation (high-pass around visor glass gloss)
    g_blur = np.asarray(
        Image.fromarray(np.clip(glass_g * 255.0, 0, 255).astype(np.uint8), mode="L").filter(
            ImageFilter.GaussianBlur(radius=10.0)
        ),
        dtype=np.float32,
    ) / 255.0
    scratch_detail = np.clip(1.0 + (glass_g - g_blur) * 1.15, 0.72, 1.12)
    clean_glass = np.clip((glass_g - 0.50) / 0.42, 0.0, 1.0)

    # Smooth curved eye-band energy emphasis running generously along the visor boomerang interior
    # (crisp dark sapphire bezel -> deep cobalt perimeter -> vibrant electric blue -> fuller icy-cyan core)
    spine_energy = np.clip((depth_field - 0.20) / 0.80, 0.0, 1.0)
    core_hot = np.clip((depth_field - 0.44) / 0.56, 0.0, 1.0) ** 1.15

    # Subtle internal diagonal sheen wave matching visor curvature
    sheen_wave = 0.90 + 0.10 * np.sin((xx * 2.2 - yy * 1.6) * math.pi * 2.0)

    # 1) HDR Visor Bloommask (deep sapphire-cobalt bevel -> electric blue -> bright icy-cyan inner core)
    # Tuned for surfaceemissivescale = 7.0 so outer border stays rich royal cobalt-sapphire,
    # mid-band glows vivid electric blue, and inner core blooms luminous icy cyan.
    e_base = (0.16 + 0.84 * (depth_field ** 0.78)) * scratch_detail * sheen_wave * (0.78 + 0.22 * clean_glass)
    br = np.clip(0.010 * (e_base ** 2.1) + 0.08 * (spine_energy ** 1.7) + 0.32 * core_hot, 0.0, 0.46)
    bg = np.clip(0.12 * (e_base ** 1.10) + 0.46 * (spine_energy ** 1.00) + 0.42 * core_hot, 0.0, 0.97)
    bb = np.clip(0.36 + 0.64 * (e_base ** 0.62), 0.0, 1.0)

    # Darken outer border right along the helmet bezel for crisp 3D recessed-glass rim
    bezel_atten = 0.26 + 0.74 * edge_bevel
    br *= bezel_atten
    bg *= bezel_atten
    bb *= bezel_atten

    # Outside visor island: bleed deep dark sapphire-cobalt (never pure black or bright cyan)
    # so mipmapping across UV borders never produces ugly dark halos or cyan leaks.
    bleed_r = np.where(visor_mask, br, 0.004)
    bleed_g = np.where(visor_mask, bg, 0.045)
    bleed_b = np.where(visor_mask, bb, 0.160)
    bloom_rgba = np.clip(
        np.stack([bleed_r, bleed_g, bleed_b, np.ones_like(bleed_r)], axis=-1) * 255.0, 0, 255
    ).astype(np.uint8)

    # 2) Rich Dark Midnight-Sapphire Metallic Glass Albedo (real dark armored glass under PBR lighting)
    ar = np.where(visor_mask, 0.020 + 0.055 * spine_energy + 0.045 * core_hot, 0.015) * scratch_detail
    ag = np.where(visor_mask, 0.065 + 0.185 * spine_energy + 0.120 * core_hot, 0.045) * scratch_detail
    ab = np.where(visor_mask, 0.160 + 0.260 * depth_field + 0.100 * core_hot, 0.120) * scratch_detail
    albedo_rgba = np.clip(np.stack([ar, ag, ab, np.ones_like(ar)], axis=-1) * 255.0, 0, 255).astype(np.uint8)

    # 3) Cool Sapphire-Tinted Armored Glass Specular (catches crisp studio & environment reflections)
    if s_rgba is not None:
        sf_s = s_rgba.astype(np.float32) / 255.0
        s_lum = 0.299 * sf_s[:, :, 0] + 0.587 * sf_s[:, :, 1] + 0.114 * sf_s[:, :, 2]
        s_mod = np.clip(s_lum / 0.20, 0.45, 1.25)
    else:
        s_mod = np.ones((size, size), dtype=np.float32)
    spec_base = (0.28 + 0.14 * clean_glass) * s_mod * scratch_detail
    sr = np.clip(spec_base * 0.78, 0.08, 0.55)
    sg = np.clip(spec_base * 0.94, 0.10, 0.68)
    sb = np.clip(spec_base * 1.15, 0.14, 0.82)
    specular_rgba = np.clip(np.stack([sr, sg, sb, np.ones_like(sr)], axis=-1) * 255.0, 0, 255).astype(np.uint8)

    # 4) Glossy Scratched-Glass Smoothness (BC4 glass_1031_g polished slightly for crisp reflections)
    smooth_val = np.clip(0.32 + 0.64 * glass_g, 0.30, 0.96)
    s_u8 = np.clip(smooth_val * 255.0, 0, 255).astype(np.uint8)
    smoothness_rgba = np.stack([s_u8, s_u8, s_u8, np.full_like(s_u8, 255)], axis=-1)

    # 5) Real Vanilla Glass Normal Map (BC5 glass_1031_n decoded to RGB tangent-space normal)
    if n_rgba is not None:
        normal_rgba = n_rgba
    else:
        normal_rgba = np.zeros((size, size, 4), dtype=np.uint8)
        normal_rgba[:, :, 0] = 128
        normal_rgba[:, :, 1] = 128
        normal_rgba[:, :, 2] = 255
        normal_rgba[:, :, 3] = 255

    return albedo_rgba, specular_rgba, smoothness_rgba, normal_rgba, bloom_rgba


def _compute_base_skull_glow_mask(base_rgba):
    import numpy as np

    bf = base_rgba.astype(np.float32) / 255.0
    r, g, b, a = bf[:, :, 0], bf[:, :, 1], bf[:, :, 2], bf[:, :, 3]
    h, w = r.shape

    yy, xx = np.mgrid[0:h, 0:w].astype(np.float32)
    nx, ny = xx / w, yy / h

    face_mask = np.clip(
        1.0 - (((nx - 0.635) / 0.16) ** 4 + ((ny - 0.56) / 0.30) ** 4), 0.0, 1.0
    )

    warm = np.clip((r - b) / 0.12, 0.0, 1.0)
    lum = 0.299 * r + 0.587 * g + 0.114 * b

    eye_spots = (
        np.exp(-(((nx - 0.633) / 0.032) ** 2 + ((ny - 0.390) / 0.068) ** 2) * 1.4) +
        np.exp(-(((nx - 0.574) / 0.030) ** 2 + ((ny - 0.515) / 0.022) ** 2) * 1.4) +
        np.exp(-(((nx - 0.684) / 0.028) ** 2 + ((ny - 0.517) / 0.022) ** 2) * 1.4) +
        np.exp(-(((nx - 0.625) / 0.032) ** 2 + ((ny - 0.695) / 0.085) ** 2) * 1.2)
    )
    hot_eye_mask = np.clip(eye_spots * np.clip((lum - 0.35) / 0.35, 0.0, 1.0), 0.0, 1.0)
    blend = np.clip(np.maximum(warm * face_mask, hot_eye_mask), 0.0, 1.0)
    intensity = np.maximum(r, np.maximum(g, b))
    return r, g, b, a, nx, ny, blend, intensity


def recolor_base_skull_to_electric_blue(base_rgba):
    """Recolor ONLY the glowing eyes, forehead eye, and nasal cavity on the
    3840x2160 skull base texture to pure electric blue; grey stone stays intact."""
    import numpy as np

    r, g, b, a, _nx, _ny, blend, intensity = _compute_base_skull_glow_mask(base_rgba)
    tb = np.clip((intensity ** 0.75) * 1.18, 0.0, 1.0)
    tg = np.clip((intensity ** 1.35) * 0.72, 0.0, 1.0)
    tr = np.clip((intensity ** 2.80) * 0.32, 0.0, 1.0)

    out_r = r * (1.0 - blend) + tr * blend
    out_g = g * (1.0 - blend) + tg * blend
    out_b = b * (1.0 - blend) + tb * blend
    return np.clip(np.stack([out_r, out_g, out_b, a], axis=-1) * 255.0, 0, 255).astype(np.uint8)


def recolor_base_skull_juicio_final(base_rgba):
    """Left eye Purga electric blue, right eye Ultra-Nightmare crimson-red,
    and forehead third eye + nasal seam split down the center with violet fusion."""
    import numpy as np

    r, g, b, a, nx, _ny, blend, intensity = _compute_base_skull_glow_mask(base_rgba)

    t_red = 1.0 / (1.0 + np.exp(-np.clip((nx - 0.633) / 0.011, -30.0, 30.0)))
    t_blue = 1.0 - t_red
    fusion = 4.0 * t_red * t_blue  # Peaks cleanly at 1.0 along center forehead eye & nose

    br = np.clip((intensity ** 2.80) * 0.32, 0.0, 1.0)
    bg = np.clip((intensity ** 1.35) * 0.72, 0.0, 1.0)
    bb = np.clip((intensity ** 0.75) * 1.18, 0.0, 1.0)

    rr = np.clip((intensity ** 0.75) * 1.18, 0.0, 1.0)
    rg = np.clip((intensity ** 1.95) * 0.22, 0.0, 1.0)
    rb = np.clip((intensity ** 2.90) * 0.14, 0.0, 1.0)

    vr = np.clip((intensity ** 0.80) * 0.92, 0.0, 1.0)
    vg = np.clip((intensity ** 1.55) * 0.24, 0.0, 1.0)
    vb = np.clip((intensity ** 0.80) * 1.08, 0.0, 1.0)

    split_r = br * t_blue + rr * t_red
    split_g = bg * t_blue + rg * t_red
    split_b = bb * t_blue + rb * t_red

    fus_mix = 0.58 * fusion
    tr = split_r * (1.0 - fus_mix) + vr * fus_mix
    tg = split_g * (1.0 - fus_mix) + vg * fus_mix
    tb = split_b * (1.0 - fus_mix) + vb * fus_mix

    out_r = r * (1.0 - blend) + tr * blend
    out_g = g * (1.0 - blend) + tg * blend
    out_b = b * (1.0 - blend) + tb * blend
    return np.clip(np.stack([out_r, out_g, out_b, a], axis=-1) * 255.0, 0, 255).astype(np.uint8)


def recolor_eyes_overlay_to_electric_blue(eyes_rgba):
    """Recolor the additive glow overlay to deep saturated electric blue."""
    import numpy as np

    ef = eyes_rgba.astype(np.float32) / 255.0
    r, g, b, a = ef[:, :, 0], ef[:, :, 1], ef[:, :, 2], ef[:, :, 3]
    heat = np.maximum(r, np.maximum(g, b))

    nb = np.clip(heat * 1.15, 0.0, 1.0)
    ng = np.clip((heat ** 1.55) * 0.52, 0.0, 1.0)
    nr = np.clip((heat ** 3.20) * 0.16, 0.0, 1.0)
    return np.clip(np.stack([nr, ng, nb, a], axis=-1) * 255.0, 0, 255).astype(np.uint8)


def recolor_eyes_overlay_juicio_final(eyes_rgba):
    """Dual-hue additive glow overlay: Purga blue (left) / crimson red (right) / violet seam."""
    import numpy as np

    ef = eyes_rgba.astype(np.float32) / 255.0
    r, g, b, a = ef[:, :, 0], ef[:, :, 1], ef[:, :, 2], ef[:, :, 3]
    h, w = r.shape
    xx = np.broadcast_to(np.arange(w, dtype=np.float32) / w, (h, w))
    heat = np.maximum(r, np.maximum(g, b))

    t_red = 1.0 / (1.0 + np.exp(-np.clip((xx - 0.532) / 0.016, -30.0, 30.0)))
    t_blue = 1.0 - t_red
    fusion = 4.0 * t_red * t_blue

    br = np.clip((heat ** 3.20) * 0.16, 0.0, 1.0)
    bg = np.clip((heat ** 1.55) * 0.52, 0.0, 1.0)
    bb = np.clip(heat * 1.15, 0.0, 1.0)

    rr = np.clip(heat * 1.15, 0.0, 1.0)
    rg = np.clip((heat ** 2.00) * 0.18, 0.0, 1.0)
    rb = np.clip((heat ** 3.20) * 0.10, 0.0, 1.0)

    vr = np.clip(heat * 0.88, 0.0, 1.0)
    vg = np.clip((heat ** 1.65) * 0.22, 0.0, 1.0)
    vb = np.clip(heat * 1.05, 0.0, 1.0)

    fus_mix = 0.60 * fusion
    nr = (br * t_blue + rr * t_red) * (1.0 - fus_mix) + vr * fus_mix
    ng = (bg * t_blue + rg * t_red) * (1.0 - fus_mix) + vg * fus_mix
    nb = (bb * t_blue + rb * t_red) * (1.0 - fus_mix) + vb * fus_mix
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


def _subdivide_bolt(p0, p1, rng: random.Random, jitter: float, steps: int = 4):
    pts = [p0, p1]
    disp = jitter
    for _ in range(steps):
        nxt = [pts[0]]
        for a, b in zip(pts[:-1], pts[1:]):
            mx = 0.5 * (a[0] + b[0])
            my = 0.5 * (a[1] + b[1])
            dx = b[0] - a[0]
            dy = b[1] - a[1]
            length = math.hypot(dx, dy) + 1e-6
            px, py = -dy / length, dx / length
            offset = rng.uniform(-disp, disp)
            nxt.append((mx + px * offset, my + py * offset))
            nxt.append(b)
        pts = nxt
        disp *= 0.56
    return pts


def paint_lightning_map(size: int, polylines: list[tuple[float, float, float, float, float]], seed: int, width_scale: float = 1.0):
    """Render jagged HDR lightning arcs + soft bloom aura as float32 HxW in [0, 1]."""
    import numpy as np
    from PIL import Image, ImageDraw, ImageFilter

    rng = random.Random(seed)
    sharp = Image.new("L", (size, size), 0)
    mid = Image.new("L", (size, size), 0)
    d_sharp = ImageDraw.Draw(sharp)
    d_mid = ImageDraw.Draw(mid)

    main_w = max(2, int(round(size * 0.0028 * width_scale)))
    halo_w = max(4, int(round(size * 0.0070 * width_scale)))
    sub_w = max(1, int(round(size * 0.0018 * width_scale)))

    for x0, y0, x1, y1, jit in polylines:
        p0 = (x0 * size, y0 * size)
        p1 = (x1 * size, y1 * size)
        pts = _subdivide_bolt(p0, p1, rng, jitter=jit * size, steps=4)
        d_sharp.line(pts, fill=245, width=main_w)
        d_mid.line(pts, fill=200, width=halo_w)
        # Fork 2 secondary crackling branches
        for b_idx in (len(pts) // 3, (2 * len(pts)) // 3):
            if 1 <= b_idx < len(pts) - 1:
                bp = pts[b_idx]
                ang = rng.uniform(-0.9, 0.9) + math.atan2(y1 - y0, x1 - x0)
                blen = rng.uniform(0.03, 0.075) * size
                bp2 = (bp[0] + math.cos(ang) * blen, bp[1] + math.sin(ang) * blen)
                bpts = _subdivide_bolt(bp, bp2, rng, jitter=jit * size * 0.65, steps=3)
                d_sharp.line(bpts, fill=190, width=sub_w)
                d_mid.line(bpts, fill=140, width=max(2, halo_w // 2))

    sharp_arr = np.asarray(sharp, dtype=np.float32) / 255.0
    aura_img = mid.filter(ImageFilter.GaussianBlur(radius=max(3.0, size * 0.0045)))
    aura_arr = np.asarray(aura_img, dtype=np.float32) / 255.0
    return np.clip(np.maximum(sharp_arr, aura_arr * 0.68), 0.0, 1.0)


def tint_bloommask_electric_blue(emissive_rgba, vein_map=None, core_boost=None, crevice_map=None, reactor_rgb=None):
    """Convert any vanilla red/orange bloommask into intense electric cyan-blue
    and composite optional jagged energy veins, BC4 AO plate crevices, & custom reactor RGB."""
    import numpy as np

    ef = emissive_rgba.astype(np.float32) / 255.0
    base_e = np.maximum(ef[:, :, 0], np.maximum(ef[:, :, 1], ef[:, :, 2]))
    total = base_e.copy()
    if crevice_map is not None:
        if crevice_map.shape != total.shape:
            from PIL import Image
            c_img = Image.fromarray((np.clip(crevice_map, 0.0, 1.0) * 255.0).astype(np.uint8), mode="L")
            crevice_map = np.asarray(c_img.resize((total.shape[1], total.shape[0]), Image.BILINEAR), dtype=np.float32) / 255.0
        total = np.maximum(total, crevice_map)
    if vein_map is not None:
        if vein_map.shape != total.shape:
            from PIL import Image
            vein_img = Image.fromarray((np.clip(vein_map, 0.0, 1.0) * 255.0).astype(np.uint8), mode="L")
            vein_map = np.asarray(vein_img.resize((total.shape[1], total.shape[0]), Image.BILINEAR), dtype=np.float32) / 255.0
        total = np.maximum(total, vein_map * 0.94)
    if core_boost is not None:
        total = np.maximum(total, core_boost)

    t = np.clip(total, 0.0, 1.0)
    r = np.clip(0.08 * (t ** 2.60), 0.0, 1.0)
    g = np.clip(0.65 * (t ** 1.25), 0.0, 1.0)
    b = np.clip(1.00 * (t ** 0.75), 0.0, 1.0)
    if reactor_rgb is not None:
        rr, rg, rb = reactor_rgb
        r = np.maximum(r, rr)
        g = np.maximum(g, rg)
        b = np.maximum(b, rb)
    a = np.ones_like(t)
    return np.clip(np.stack([r, g, b, a], axis=-1) * 255.0, 0, 255).astype(np.uint8)


def recolor_red_leds_to_cyan(albedo_rgba, emissive_mask=None, cyan_tint=None):
    """Recolor saturated crimson LEDs / runes on armor & shield albedo to icy cyan-blue."""
    import numpy as np

    af = albedo_rgba.astype(np.float32) / 255.0
    r, g, b, a = af[:, :, 0], af[:, :, 1], af[:, :, 2], af[:, :, 3]
    red_led = np.clip(((r - g) - 0.16) / 0.18, 0.0, 1.0) * np.clip(((r - b) - 0.16) / 0.18, 0.0, 1.0)
    red_led *= np.clip((r - 0.28) / 0.20, 0.0, 1.0)
    if emissive_mask is not None:
        if emissive_mask.shape != r.shape:
            from PIL import Image
            em_img = Image.fromarray((np.clip(emissive_mask, 0.0, 1.0) * 255.0).astype(np.uint8), mode="L")
            emissive_mask = np.asarray(em_img.resize((r.shape[1], r.shape[0]), Image.BILINEAR), dtype=np.float32) / 255.0
        red_led = np.clip(np.maximum(red_led, emissive_mask * 0.95), 0.0, 1.0)

    intensity = np.clip(np.maximum(r, np.maximum(g, b)) * 1.15, 0.25, 1.0)
    tr = 0.42 * intensity
    tg = 0.92 * intensity
    tb = 1.00 * intensity

    out_r = r * (1.0 - red_led) + tr * red_led
    out_g = g * (1.0 - red_led) + tg * red_led
    out_b = b * (1.0 - red_led) + tb * red_led

    if cyan_tint is not None:
        if cyan_tint.shape != r.shape:
            from PIL import Image
            ct_img = Image.fromarray((np.clip(cyan_tint, 0.0, 1.0) * 255.0).astype(np.uint8), mode="L")
            cyan_tint = np.asarray(ct_img.resize((r.shape[1], r.shape[0]), Image.BILINEAR), dtype=np.float32) / 255.0
        mix = np.clip(cyan_tint * 0.55, 0.0, 0.65)
        out_r = out_r * (1.0 - mix) + 0.30 * mix
        out_g = out_g * (1.0 - mix) + 0.86 * mix
        out_b = out_b * (1.0 - mix) + 1.00 * mix

    return np.clip(np.stack([out_r, out_g, out_b, a], axis=-1) * 255.0, 0, 255).astype(np.uint8)


def extract_red_led_mask(albedo_rgba):
    import numpy as np

    af = albedo_rgba.astype(np.float32) / 255.0
    r, g, b = af[:, :, 0], af[:, :, 1], af[:, :, 2]
    m = np.clip(((r - g) - 0.18) / 0.16, 0.0, 1.0) * np.clip(((r - b) - 0.18) / 0.16, 0.0, 1.0)
    return m * np.clip((r - 0.32) / 0.18, 0.0, 1.0)


def generate_shield_textures(sdb_index: StreamDbIndex, cm_bims: dict, wh_bims: dict, oo2):
    """Produce olive shield_a_hellwalker, gold shield_a_hellwalker_gold, and HDR shield_a_hellwalker_e."""
    import numpy as np
    from PIL import Image, ImageFilter

    shield_base = extract_bim_rgba(sdb_index, cm_bims.get("shield_a"), oo2, 1024, 2048, target_dim=2048)
    shield_e_raw = extract_bim_rgba(sdb_index, cm_bims.get("shield_a_e"), oo2, 512, 2048, target_dim=2048)
    shield_gold_src = extract_bim_rgba(
        sdb_index, cm_bims.get("set_a_shield") or wh_bims.get("set_a_shield"), oo2, 1024, 2048, target_dim=2048
    )
    shield_rune_src = extract_bim_rgba(sdb_index, wh_bims.get("shield_set_t_e"), oo2, 512, 2048, target_dim=2048)

    if shield_base is None:
        return None, None, None

    h, w = shield_base.shape[:2]
    yy, xx = np.mgrid[0:h, 0:w].astype(np.float32)
    nx, ny = xx / w, yy / h

    # Front shield face is centered at (0.305, 0.692) with saw rim around r=0.252..0.282
    dist_front = np.hypot(nx - 0.305, ny - 0.692)
    front_disc = dist_front < 0.145
    front_outer_rim = np.exp(-((dist_front - 0.262) / 0.013) ** 2) * (ny > 0.38) * (nx < 0.62)

    # Prefer crisp, unchipped Slayer center rune from set_t bloommask; fallback to vanilla red rune
    if shield_rune_src is not None:
        rf = shield_rune_src.astype(np.float32) / 255.0
        rune_raw = np.maximum(rf[:, :, 0], np.maximum(rf[:, :, 1], rf[:, :, 2]))
        rune_mask = np.clip((rune_raw - 0.06) / 0.55, 0.0, 1.0) * front_disc
    else:
        af = shield_base.astype(np.float32) / 255.0
        rune_mask = np.clip(((af[:, :, 0] - af[:, :, 1]) - 0.08) / 0.10, 0.0, 1.0) * front_disc

    # Extract rear LED hub dot at (0.725, 0.650) + vanilla 8 rim LEDs from shield_a_e
    if shield_e_raw is not None:
        ef = shield_e_raw.astype(np.float32) / 255.0
        base_leds = np.maximum(ef[:, :, 0], np.maximum(ef[:, :, 1], ef[:, :, 2]))
    else:
        base_leds = np.exp(-((nx - 0.725) ** 2 + (ny - 0.650) ** 2) / (0.012 ** 2))

    # Branching lightning bolts radiating from the center Slayer rune to the sawteeth rim
    bolt_lines = []
    for i in range(12):
        ang = (2.0 * math.pi * i) / 12.0 + 0.18
        r0 = 0.052 if (i % 2 == 0) else 0.070
        r1 = 0.254
        bolt_lines.append((
            0.305 + r0 * math.cos(ang),
            0.692 + r0 * math.sin(ang),
            0.305 + r1 * math.cos(ang + 0.08 * math.sin(i)),
            0.692 + r1 * math.sin(ang + 0.08 * math.sin(i)),
            0.018,
        ))
    # Rear shield inner electric-blue perimeter ring lines around (0.725, 0.275)
    for i in range(6):
        ang = (2.0 * math.pi * i) / 6.0
        bolt_lines.append((
            0.725 + 0.125 * math.cos(ang),
            0.275 + 0.125 * math.sin(ang),
            0.725 + 0.215 * math.cos(ang + 0.30),
            0.275 + 0.215 * math.sin(ang + 0.30),
            0.014,
        ))

    lightning_map = paint_lightning_map(w, bolt_lines, seed=202612, width_scale=1.40)
    lightning_map *= (dist_front < 0.275) | (np.hypot(nx - 0.725, ny - 0.275) < 0.245)

    # Dilated soft halo around the Slayer rune
    rune_img = Image.fromarray((np.clip(rune_mask, 0.0, 1.0) * 255.0).astype(np.uint8), mode="L")
    rune_halo = np.asarray(rune_img.filter(ImageFilter.GaussianBlur(radius=11.0)), dtype=np.float32) / 255.0

    # Combine shield HDR bloommask: deep electric-blue curve so scale=8 stays saturated cyan-blue
    shield_emissive_scalar = np.clip(
        np.maximum.reduce([
            base_leds,
            rune_mask * 1.0,
            rune_halo * 0.56,
            lightning_map * 0.96,
            front_outer_rim * 0.58,
        ]),
        0.0,
        1.0,
    )
    sr = np.clip(0.08 * (shield_emissive_scalar ** 2.60) + 0.18 * (rune_mask ** 1.40), 0.0, 1.0)
    sg = np.clip(0.65 * (shield_emissive_scalar ** 1.25) + 0.16 * (rune_mask ** 1.20), 0.0, 1.0)
    sb = np.clip(1.00 * (shield_emissive_scalar ** 0.75), 0.0, 1.0)
    shield_e = np.clip(np.stack([sr, sg, sb, np.ones_like(sr)], axis=-1) * 255.0, 0, 255).astype(np.uint8)

    # Olive Hellwalker shield albedo: turn rune & LEDs icy cyan, etch crisp cyan lightning glow
    tint_overlay = np.clip(np.maximum(lightning_map * 0.80, front_outer_rim * 0.40), 0.0, 1.0)
    shield_hw = recolor_red_leds_to_cyan(
        shield_base,
        emissive_mask=np.maximum(rune_mask, base_leds),
        cyan_tint=tint_overlay,
    )

    # Gold Hellwalker Dorado shield albedo
    if shield_gold_src is not None:
        gf = shield_gold_src.astype(np.float32) / 255.0
        # On set_a gold shield, Slayer rune & hub dot are golden yellow-orange: blend using extracted rune_mask!
        gold_hub = np.exp(-((nx - 0.725) ** 2 + (ny - 0.650) ** 2) / (0.010 ** 2))
        rune_or_hub = np.clip(np.maximum(np.maximum(rune_mask, gold_hub), base_leds), 0.0, 1.0)
        gr = gf[:, :, 0] * (1.0 - rune_or_hub) + 0.36 * rune_or_hub
        gg = gf[:, :, 1] * (1.0 - rune_or_hub) + 0.88 * rune_or_hub
        gb = gf[:, :, 2] * (1.0 - rune_or_hub) + 1.00 * rune_or_hub
        mix = np.clip(tint_overlay * 0.80, 0.0, 0.88)
        gr = gr * (1.0 - mix) + 0.14 * mix
        gg = gg * (1.0 - mix) + 0.80 * mix
        gb = gb * (1.0 - mix) + 1.00 * mix
        shield_hw_gold = np.clip(np.stack([gr, gg, gb, gf[:, :, 3]], axis=-1) * 255.0, 0, 255).astype(np.uint8)
    else:
        # Fallback if warehouse shield albedo could not be decoded: forge warm metallic gold body
        bf = shield_hw.astype(np.float32) / 255.0
        lum = 0.299 * bf[:, :, 0] + 0.587 * bf[:, :, 1] + 0.114 * bf[:, :, 2]
        keep_cyan = np.clip(np.maximum.reduce([rune_mask, base_leds, tint_overlay]), 0.0, 1.0)
        gr = np.clip(lum * 1.48 + 0.06, 0.0, 1.0)
        gg = np.clip(lum * 1.12 + 0.03, 0.0, 1.0)
        gb = np.clip(lum * 0.42, 0.0, 1.0)
        shield_hw_gold = np.clip(
            np.stack([
                gr * (1.0 - keep_cyan) + bf[:, :, 0] * keep_cyan,
                gg * (1.0 - keep_cyan) + bf[:, :, 1] * keep_cyan,
                gb * (1.0 - keep_cyan) + bf[:, :, 2] * keep_cyan,
                bf[:, :, 3],
            ], axis=-1) * 255.0,
            0, 255,
        ).astype(np.uint8)

    return shield_hw, shield_hw_gold, shield_e


def generate_armor_textures_and_decls(sdb_index: StreamDbIndex, base_dir: str, out_mod_dir: str, oo2) -> tuple[list[str], int, int]:
    """Generate local Slayer armor/shield textures and material2 decls into out_mod_dir.

    Returns (relative_image_paths, png_count, material_decl_count).
    """
    import numpy as np
    from PIL import Image

    cm_res = os.path.join(base_dir, "common.resources")
    wh_res = os.path.join(base_dir, "warehouse.resources")
    cm_bims = read_vanilla_bims(cm_res, set(VANILLA_SKIN_BIMS.values()), oo2)
    wh_bims = read_vanilla_bims(wh_res, set(WAREHOUSE_SKIN_BIMS.values()), oo2)

    cm_by_key = {k: cm_bims.get(v) for k, v in VANILLA_SKIN_BIMS.items()}
    wh_by_key = {k: wh_bims.get(v) for k, v in WAREHOUSE_SKIN_BIMS.items()}

    saved_by_kind: dict[str, list[str]] = {
        "albedo": [],
        "specular": [],
        "smoothness": [],
        "normal": [],
        "bloommask": [],
    }

    def save_png(rel_path: str, arr, mtlkind: str):
        full = os.path.join(out_mod_dir, rel_path.replace("/", os.sep))
        os.makedirs(os.path.dirname(full), exist_ok=True)
        Image.fromarray(arr, mode="RGBA").save(full, format="PNG")
        saved_by_kind[mtlkind].append(rel_path)

    # 1) Shield Saw textures
    shield_hw, shield_hw_gold, shield_e = generate_shield_textures(sdb_index, cm_by_key, wh_by_key, oo2)
    if shield_hw is not None:
        save_png(SHIELD_HW_REL, shield_hw, "albedo")
    if shield_hw_gold is not None:
        save_png(SHIELD_HW_GOLD_REL, shield_hw_gold, "albedo")
    if shield_e is not None:
        save_png(SHIELD_HW_E_REL, shield_e, "bloommask")

    # 1b) Visor (1031) Option 1 PBR + UV-contoured HDR bloommask
    visor_prefix = "image/models/customization/characters/doomslayer/hellwalker/1031/doomslayer_hellwalker_glass_1031"
    v_alb, v_spec, v_smooth, v_norm, v_bloom = generate_visor_1031_textures(sdb_index, cm_by_key, wh_by_key, oo2, size=1024)
    save_png(f"{visor_prefix}.png", v_alb, "albedo")
    save_png(f"{visor_prefix}_s.png", v_spec, "specular")
    save_png(f"{visor_prefix}_g.png", v_smooth, "smoothness")
    save_png(f"{visor_prefix}_n.png", v_norm, "normal")
    save_png(f"{visor_prefix}_e.png", v_bloom, "bloommask")

    # 2) Armor glow vein polylines + BC4 AO plate-crevice glow (audited directly against md6mesh UDIMs & BC4 AO maps)
    emissive_size = 1024
    yy_e, xx_e = np.mgrid[0:emissive_size, 0:emissive_size].astype(np.float32) / emissive_size

    # Extract vanilla BC4 AO maps for pixel-perfect plate-crevice glow
    ao_1002_rgba = extract_bim_rgba(sdb_index, cm_by_key.get("torso_1002_ao"), oo2, 512, 2048, target_dim=emissive_size, fmt_hint="bc4")
    ao_1006_rgba = extract_bim_rgba(sdb_index, cm_by_key.get("torso_1006_ao"), oo2, 512, 2048, target_dim=emissive_size, fmt_hint="bc4")
    ao_1011_rgba = extract_bim_rgba(sdb_index, cm_by_key.get("arms_1011_ao"), oo2, 512, 2048, target_dim=emissive_size, fmt_hint="bc4")
    ao_1012_rgba = extract_bim_rgba(sdb_index, cm_by_key.get("arms_1012_ao"), oo2, 512, 2048, target_dim=emissive_size, fmt_hint="bc4")
    ao_1015_rgba = extract_bim_rgba(sdb_index, cm_by_key.get("arms_1015_ao"), oo2, 512, 2048, target_dim=emissive_size, fmt_hint="bc4")
    ao_1016_rgba = extract_bim_rgba(sdb_index, cm_by_key.get("arms_1016_ao"), oo2, 512, 2048, target_dim=emissive_size, fmt_hint="bc4")

    # Clean up any legacy 1017 belt files left over from generator v9 (belt shells stay clean vanilla/gold)
    for stale_rel in (
        os.path.join("image", "models", "customization", "characters", "doomslayer", "hellwalker", "1017"),
        os.path.join("decls", "material2", "models", "customization", "characters", "doomslayer", "hellwalker", "1017"),
        os.path.join("decls", "material2", "models", "customization", "characters", "doomslayer", "hellwalker_gold", "1017"),
    ):
        stale_abs = os.path.join(out_mod_dir, stale_rel)
        if os.path.isdir(stale_abs):
            shutil.rmtree(stale_abs, ignore_errors=True)

    # Clean region masks excluding small non-armor UV cutouts seen in BC4 AO maps
    mask_1002 = ~(((yy_e < 0.11) & (xx_e > 0.10) & (xx_e < 0.25)) | ((yy_e < 0.11) & (xx_e > 0.49) & (xx_e < 0.63)))
    mask_1012 = ~((xx_e > 0.38) & (xx_e < 0.56) & (yy_e > 0.12) & (yy_e < 0.24)) & ~((xx_e < 0.30) & (yy_e > 0.54))
    mask_1016 = ~((yy_e < 0.12) & (xx_e > 0.62))

    crev_1002 = extract_ao_crevices(ao_1002_rgba, emissive_size, strength=0.90, blur_radius=18.0, depth_thresh=0.88, depth_span=0.42, valley_span=0.25, region_mask=mask_1002)
    # Pre-blur 1006 AO slightly & disable fine_valley so fine chainmail dots stay dark while collar rims & ab ribs blaze
    crev_1006 = extract_ao_crevices(ao_1006_rgba, emissive_size, strength=0.86, blur_radius=20.0, depth_thresh=0.82, depth_span=0.44, valley_span=0.24, pre_blur=3.2, fine_weight=0.0)
    crev_1011 = extract_ao_crevices(ao_1011_rgba, emissive_size, strength=0.78, blur_radius=16.0, depth_thresh=0.84, depth_span=0.46, valley_span=0.28)
    crev_1012 = extract_ao_crevices(ao_1012_rgba, emissive_size, strength=0.78, blur_radius=16.0, depth_thresh=0.84, depth_span=0.46, valley_span=0.28, region_mask=mask_1012)
    crev_1015 = extract_ao_crevices(ao_1015_rgba, emissive_size, strength=0.80, blur_radius=16.0, depth_thresh=0.85, depth_span=0.46, valley_span=0.28)
    crev_1016 = extract_ao_crevices(ao_1016_rgba, emissive_size, strength=0.88, blur_radius=16.0, depth_thresh=0.86, depth_span=0.44, valley_span=0.26, region_mask=mask_1016)

    veins_1001 = paint_lightning_map(emissive_size, [
        # Helmet dome, cheek, jaw, and collar armor islands
        (0.42, 0.52, 0.62, 0.42, 0.018),
        (0.58, 0.40, 0.70, 0.58, 0.018),
        (0.38, 0.08, 0.50, 0.22, 0.016),
        (0.82, 0.54, 0.90, 0.82, 0.016),
        (0.16, 0.80, 0.38, 0.90, 0.016),
        (0.64, 0.78, 0.82, 0.92, 0.016),
    ], seed=1001, width_scale=1.15)
    veins_1002 = paint_lightning_map(emissive_size, [
        # REAL segmented abdomen plates (y=0.0..0.52) — organic jagged energy arcing between stacked ab plates
        (0.06, 0.17, 0.42, 0.13, 0.024),
        (0.58, 0.13, 0.92, 0.19, 0.024),
        (0.08, 0.25, 0.46, 0.30, 0.024),
        (0.54, 0.29, 0.90, 0.24, 0.024),
        (0.08, 0.40, 0.44, 0.36, 0.024),
        (0.54, 0.37, 0.90, 0.42, 0.024),
        (0.20, 0.49, 0.78, 0.47, 0.024),
        (0.28, 0.16, 0.40, 0.37, 0.022),
        (0.64, 0.18, 0.76, 0.46, 0.022),
        # Ribbed abdominal slats (x=0.0..0.42, y=0.52..0.98) + lower flank plates
        (0.08, 0.58, 0.34, 0.68, 0.022),
        (0.10, 0.76, 0.36, 0.86, 0.022),
        (0.18, 0.62, 0.28, 0.92, 0.022),
        (0.50, 0.62, 0.57, 0.90, 0.020),
        (0.66, 0.64, 0.90, 0.86, 0.022),
    ], seed=1002, width_scale=1.22)
    veins_1003 = paint_lightning_map(emissive_size, [
        # Organic Y-branching arcs from pauldron rims/spikes across both primary green shoulder islands
        (0.08, 0.66, 0.28, 0.74, 0.020),
        (0.28, 0.74, 0.40, 0.62, 0.018),
        (0.22, 0.72, 0.14, 0.88, 0.018),
        (0.28, 0.74, 0.36, 0.88, 0.016),
        (0.54, 0.64, 0.74, 0.72, 0.020),
        (0.74, 0.72, 0.88, 0.56, 0.018),
        (0.60, 0.84, 0.80, 0.76, 0.018),
        (0.68, 0.54, 0.80, 0.65, 0.016),
    ], seed=1003, width_scale=1.25)
    veins_1004 = paint_lightning_map(emissive_size, [
        # Chest reactor halo & branching cracks strictly on metallic chest armor (off brown leather pouch)
        (0.375, 0.23, 0.26, 0.15, 0.016),
        (0.435, 0.295, 0.55, 0.36, 0.016),
        (0.312, 0.365, 0.18, 0.48, 0.018),
        # Left upper chest plate (above brown leather pouch)
        (0.06, 0.42, 0.32, 0.52, 0.018),
        (0.10, 0.28, 0.24, 0.40, 0.016),
        # Center & right metallic chest plates
        (0.50, 0.42, 0.68, 0.66, 0.020),
        (0.57, 0.52, 0.47, 0.64, 0.016),
        (0.74, 0.48, 0.88, 0.66, 0.020),
        (0.68, 0.74, 0.88, 0.90, 0.018),
    ], seed=1004, width_scale=1.25)

    # Upgraded radial chest reactor (exact center 0.375, 0.316; bounds x=[0.305..0.438] y=[0.246..0.385])
    # Shines directly through the real refractive glass_bulb_1031 dome:
    # deep-sapphire outer halo -> bright electric-blue ring -> blazing icy-white-cyan center dot!
    r_dist = np.hypot(xx_e - 0.375, yy_e - 0.316)
    r_halo = np.exp(-((r_dist / 0.062) ** 2.2))
    r_ring = np.exp(-(((r_dist - 0.036) / 0.012) ** 2))
    r_core = np.exp(-((r_dist / 0.019) ** 2.0))
    reactor_boost = np.clip(np.maximum(r_halo * 0.72, np.maximum(r_ring * 0.92, r_core)), 0.0, 1.0)
    reactor_r = np.clip(0.015 * r_halo + 0.10 * r_ring + 0.58 * r_core, 0.0, 1.0)
    reactor_g = np.clip(0.24 * r_halo + 0.66 * r_ring + 0.95 * r_core, 0.0, 1.0)
    reactor_b = np.clip(0.88 * r_halo + 1.00 * r_ring + 1.00 * r_core, 0.0, 1.0)
    reactor_rgb = (reactor_r, reactor_g, reactor_b)

    veins_1005 = paint_lightning_map(emissive_size, [
        # Back & side torso armor plates (avoiding top-center brown leather)
        (0.08, 0.22, 0.32, 0.46, 0.020),
        (0.60, 0.24, 0.88, 0.44, 0.020),
        (0.22, 0.68, 0.50, 0.90, 0.020),
        (0.56, 0.56, 0.78, 0.78, 0.018),
        (0.06, 0.56, 0.24, 0.74, 0.018),
    ], seed=1005, width_scale=1.20)
    veins_1006 = paint_lightning_map(emissive_size, [
        # REAL neck collar & under-abs undersuit (doomslayer_md_shirt_base)
        # Neck collar rim underglow arcs (curved collar bands)
        (0.12, 0.24, 0.42, 0.35, 0.022),
        (0.10, 0.42, 0.40, 0.54, 0.022),
        (0.60, 0.38, 0.88, 0.50, 0.022),
        (0.62, 0.56, 0.88, 0.68, 0.020),
        # Inner-abdomen ribbed undersuit core (bottom-left x=0.05..0.46, y=0.66..0.96)
        (0.10, 0.73, 0.42, 0.78, 0.022),
        (0.10, 0.86, 0.40, 0.82, 0.022),
        (0.22, 0.69, 0.30, 0.93, 0.020),
    ], seed=1006, width_scale=1.18)
    veins_1011 = paint_lightning_map(emissive_size, [
        # Right forearm & gauntlet (visible in 1P + 3P), organic branching arcs off black UV gutter
        (0.14, 0.50, 0.36, 0.72, 0.024),
        (0.24, 0.60, 0.16, 0.74, 0.018),
        (0.62, 0.52, 0.86, 0.72, 0.024),
        (0.74, 0.62, 0.84, 0.50, 0.018),
        (0.28, 0.14, 0.50, 0.30, 0.020),
        (0.64, 0.20, 0.84, 0.36, 0.020),
        (0.08, 0.24, 0.24, 0.42, 0.018),
    ], seed=1011, width_scale=1.35)
    veins_1012 = paint_lightning_map(emissive_size, [
        # REAL left forearm & gauntlet (retargeted onto actual 1012_ao/albedo metallic & green islands)
        (0.50, 0.34, 0.68, 0.44, 0.020),
        (0.50, 0.54, 0.68, 0.64, 0.020),
        (0.36, 0.76, 0.52, 0.90, 0.020),
        (0.08, 0.10, 0.34, 0.32, 0.020),
        (0.10, 0.32, 0.32, 0.46, 0.018),
        (0.74, 0.10, 0.92, 0.38, 0.020),
        (0.74, 0.40, 0.92, 0.60, 0.018),
        (0.76, 0.66, 0.92, 0.90, 0.020),
    ], seed=1012, width_scale=1.35)
    veins_1015 = paint_lightning_map(emissive_size, [
        # REAL thigh plates (expanded across main front/outer thigh armor y=0.05..0.68 + lower plates)
        (0.06, 0.22, 0.36, 0.38, 0.020),
        (0.08, 0.44, 0.34, 0.58, 0.020),
        (0.36, 0.20, 0.68, 0.34, 0.020),
        (0.34, 0.44, 0.66, 0.60, 0.022),
        (0.48, 0.26, 0.58, 0.56, 0.018),
        (0.74, 0.14, 0.94, 0.42, 0.020),
        (0.74, 0.44, 0.92, 0.64, 0.018),
        (0.10, 0.74, 0.38, 0.90, 0.018),
        (0.54, 0.74, 0.68, 0.92, 0.018),
        (0.72, 0.70, 0.88, 0.88, 0.018),
    ], seed=1015, width_scale=1.30)
    veins_1016 = paint_lightning_map(emissive_size, [
        # REAL shins, greaves, and boots (doomslayer_md_boots_base) — dramatic lightning arcs along armored plates
        (0.06, 0.12, 0.38, 0.36, 0.022),
        (0.08, 0.38, 0.40, 0.62, 0.022),
        (0.22, 0.16, 0.28, 0.58, 0.018),
        (0.48, 0.18, 0.88, 0.34, 0.022),
        (0.50, 0.38, 0.92, 0.58, 0.022),
        (0.48, 0.48, 0.76, 0.92, 0.024),
        (0.64, 0.52, 0.54, 0.88, 0.020),
        (0.80, 0.64, 0.94, 0.92, 0.020),
        (0.08, 0.68, 0.36, 0.94, 0.022),
        (0.26, 0.70, 0.14, 0.92, 0.018),
    ], seed=1016, width_scale=1.40)

    # Extract vanilla albedos & bloommasks
    torso_1001 = extract_bim_rgba(sdb_index, cm_by_key.get("torso_1001"), oo2, 1024, 2048, target_dim=2048)
    torso_1004 = extract_bim_rgba(sdb_index, cm_by_key.get("torso_1004"), oo2, 1024, 2048, target_dim=2048)
    gold_1001 = extract_bim_rgba(sdb_index, wh_by_key.get("set_a_1001"), oo2, 1024, 2048, target_dim=2048)
    gold_1004 = extract_bim_rgba(sdb_index, wh_by_key.get("set_a_1004"), oo2, 1024, 2048, target_dim=2048)

    e_1002 = extract_bim_rgba(sdb_index, cm_by_key.get("torso_1002_e"), oo2, 512, 2048, target_dim=emissive_size)
    e_1004 = extract_bim_rgba(sdb_index, cm_by_key.get("torso_1004_e"), oo2, 512, 2048, target_dim=emissive_size)
    e_1005 = extract_bim_rgba(sdb_index, cm_by_key.get("torso_1005_e"), oo2, 512, 2048, target_dim=emissive_size)
    e_1011 = extract_bim_rgba(sdb_index, cm_by_key.get("arms_1011_e"), oo2, 512, 2048, target_dim=emissive_size)
    e_1012 = extract_bim_rgba(sdb_index, cm_by_key.get("arms_1012_e"), oo2, 512, 2048, target_dim=emissive_size)

    blank_e = np.zeros((emissive_size, emissive_size, 4), dtype=np.uint8)
    led_1001_mask = None
    if torso_1001 is not None:
        led_1001_mask = extract_red_led_mask(torso_1001)
        led_1001_resized = np.asarray(
            Image.fromarray((led_1001_mask * 255.0).astype(np.uint8), mode="L").resize(
                (emissive_size, emissive_size), Image.BILINEAR
            ),
            dtype=np.float32,
        ) / 255.0
        hw_1001_albedo = recolor_red_leds_to_cyan(torso_1001, emissive_mask=led_1001_mask, cyan_tint=veins_1001 * 0.55)
        save_png("image/models/customization/characters/doomslayer/hellwalker/1001/doomslayer_hellwalker_torso_1001.png", hw_1001_albedo, "albedo")
        if gold_1001 is not None:
            hw_g_1001_albedo = recolor_red_leds_to_cyan(gold_1001, emissive_mask=led_1001_mask, cyan_tint=veins_1001 * 0.50)
            save_png("image/models/customization/characters/doomslayer/hellwalker_gold/1001/doomslayer_hellwalker_gold_torso_1001.png", hw_g_1001_albedo, "albedo")
    else:
        led_1001_resized = None

    e_1004_mask = (np.maximum(e_1004[:, :, 0], e_1004[:, :, 1]).astype(np.float32) / 255.0) if e_1004 is not None else None
    if torso_1004 is not None:
        hw_1004_albedo = recolor_red_leds_to_cyan(torso_1004, emissive_mask=e_1004_mask, cyan_tint=np.maximum(veins_1004 * 0.65, reactor_boost * 0.85))
        save_png("image/models/customization/characters/doomslayer/hellwalker/1004/doomslayer_hellwalker_torso_1004.png", hw_1004_albedo, "albedo")
        if gold_1004 is not None:
            hw_g_1004_albedo = recolor_red_leds_to_cyan(gold_1004, emissive_mask=e_1004_mask, cyan_tint=np.maximum(veins_1004 * 0.60, reactor_boost * 0.85))
            save_png("image/models/customization/characters/doomslayer/hellwalker_gold/1004/doomslayer_hellwalker_gold_torso_1004.png", hw_g_1004_albedo, "albedo")

    # Save shared HDR electric-blue bloommasks for slots 1001..1006, 1011, 1012, 1015, 1016 (1017 belt omitted cleanly)
    bloom_specs = [
        ("1001", "doomslayer_hellwalker_torso_1001_e.png", blank_e, veins_1001, led_1001_resized, None, None),
        ("1002", "doomslayer_hellwalker_torso_1002_e.png", e_1002 if e_1002 is not None else blank_e, veins_1002, None, crev_1002, None),
        ("1003", "doomslayer_hellwalker_torso_1003_e.png", blank_e, veins_1003, None, None, None),
        ("1004", "doomslayer_hellwalker_torso_1004_e.png", e_1004 if e_1004 is not None else blank_e, veins_1004, reactor_boost, None, reactor_rgb),
        ("1005", "doomslayer_hellwalker_torso_1005_e.png", e_1005 if e_1005 is not None else blank_e, veins_1005, None, None, None),
        ("1006", "doomslayer_hellwalker_torso_1006_e.png", blank_e, veins_1006, None, crev_1006, None),
        ("1011", "doomslayer_hellwalker_arms_legs_1011_e.png", e_1011 if e_1011 is not None else blank_e, veins_1011, None, crev_1011, None),
        ("1012", "doomslayer_hellwalker_arms_legs_1012_e.png", e_1012 if e_1012 is not None else blank_e, veins_1012, None, crev_1012, None),
        ("1015", "doomslayer_hellwalker_arms_legs_1015_e.png", blank_e, veins_1015, None, crev_1015, None),
        ("1016", "doomslayer_hellwalker_arms_legs_1016_e.png", blank_e, veins_1016, None, crev_1016, None),
    ]
    for slot, fname, base_e_arr, veins, core, crev, r_rgb in bloom_specs:
        out_arr = tint_bloommask_electric_blue(base_e_arr, vein_map=veins, core_boost=core, crevice_map=crev, reactor_rgb=r_rgb)
        save_png(f"image/models/customization/characters/doomslayer/hellwalker/{slot}/{fname}", out_arr, "bloommask")

    # 3) Write virtual material2 decls into out_mod_dir/decls/material2/
    mat_root = os.path.join(out_mod_dir, "decls", "material2")
    decls_written = 0

    def write_decl(rel_decl: str, body: str):
        nonlocal decls_written
        p = os.path.join(mat_root, rel_decl.replace("/", os.sep))
        os.makedirs(os.path.dirname(p), exist_ok=True)
        with open(p, "w", encoding="utf-8", newline="\n") as f:
            f.write(body)
        decls_written += 1

    def make_mat_decl(
        parent: str,
        bloom_fp: str | None,
        albedo_fp: str | None,
        emissive_scale: float | int | None,
        disable_instance_emissive: bool = True,
    ):
        lines = ["{", f'\tinherit = "{parent}";', "\tedit = {"]
        if bloom_fp or albedo_fp:
            lines.append("\t\tRenderLayers = {")
            lines.append("\t\t\titem[0] = {")
            lines.append("\t\t\t\tparms = {")
            if bloom_fp:
                lines.append("\t\t\t\t\tbloommaskmap = {")
                lines.append(f'\t\t\t\t\t\tfilePath = "{bloom_fp}";')
                lines.append("\t\t\t\t\t\toptions = {")
                lines.append("\t\t\t\t\t\t\tminMip = 0;")
                lines.append("\t\t\t\t\t\t}")
                lines.append("\t\t\t\t\t}")
            if albedo_fp:
                lines.append("\t\t\t\t\talbedo = {")
                lines.append(f'\t\t\t\t\t\tfilePath = "{albedo_fp}";')
                lines.append("\t\t\t\t\t\toptions = {")
                lines.append("\t\t\t\t\t\t\tminMip = 0;")
                lines.append("\t\t\t\t\t\t}")
                lines.append("\t\t\t\t\t}")
            lines.append("\t\t\t\t}")
            lines.append("\t\t\t}")
            lines.append("\t\t}")
        if emissive_scale is not None or disable_instance_emissive:
            lines.append("\t\tParms = {")
            if emissive_scale is not None:
                lines.append(f"\t\t\tsurfaceemissivescale = {emissive_scale};")
            if disable_instance_emissive:
                lines.append("\t\t\tenableinstanceemissivecolor = 0;")
            lines.append("\t\t}")
        lines.append("\t}")
        lines.append("}\n")
        return "\n".join(lines)

    # 3a) Visor (Option 1: glossy scratched PBR glass + UV-contoured HDR bloommask) & Refractive Chest Core
    visor_base_fp = "models/customization/characters/doomslayer/hellwalker/1031/doomslayer_hellwalker_glass_1031"
    visor_pbr_decl = (
        "{\n"
        '\tinherit = "template/character";\n'
        "\tedit = {\n"
        "\t\tRenderLayers = {\n"
        "\t\t\titem[0] = {\n"
        "\t\t\t\tparms = {\n"
        "\t\t\t\t\tbloommaskmap = {\n"
        f'\t\t\t\t\t\tfilePath = "{visor_base_fp}_e.png";\n'
        "\t\t\t\t\t\toptions = {\n"
        "\t\t\t\t\t\t\tminMip = 0;\n"
        "\t\t\t\t\t\t}\n"
        "\t\t\t\t\t}\n"
        "\t\t\t\t\tsmoothness = {\n"
        f'\t\t\t\t\t\tfilePath = "{visor_base_fp}_g.png";\n'
        "\t\t\t\t\t\toptions = {\n"
        "\t\t\t\t\t\t\tminMip = 0;\n"
        "\t\t\t\t\t\t}\n"
        "\t\t\t\t\t}\n"
        "\t\t\t\t\tnormal = {\n"
        f'\t\t\t\t\t\tfilePath = "{visor_base_fp}_n.png";\n'
        "\t\t\t\t\t\toptions = {\n"
        "\t\t\t\t\t\t\tminMip = 0;\n"
        "\t\t\t\t\t\t}\n"
        "\t\t\t\t\t}\n"
        "\t\t\t\t\tspecular = {\n"
        f'\t\t\t\t\t\tfilePath = "{visor_base_fp}_s.png";\n'
        "\t\t\t\t\t\toptions = {\n"
        "\t\t\t\t\t\t\tminMip = 0;\n"
        "\t\t\t\t\t\t}\n"
        "\t\t\t\t\t}\n"
        "\t\t\t\t\talbedo = {\n"
        f'\t\t\t\t\t\tfilePath = "{visor_base_fp}.png";\n'
        "\t\t\t\t\t\toptions = {\n"
        "\t\t\t\t\t\t\tminMip = 0;\n"
        "\t\t\t\t\t\t}\n"
        "\t\t\t\t\t}\n"
        "\t\t\t\t}\n"
        "\t\t\t}\n"
        "\t\t}\n"
        "\t\tParms = {\n"
        "\t\t\tsurfaceemissivescale = 7.0;\n"
        "\t\t\tenableinstanceemissivecolor = 0;\n"
        "\t\t}\n"
        "\t}\n"
        "}\n"
    )
    write_decl("models/customization/characters/doomslayer/hellwalker/1031/doomslayer_hellwalker_glass_1031.decl", visor_pbr_decl)
    write_decl("models/customization/characters/doomslayer/hellwalker/1031/doomslayer_hellwalker_glass_clawed.decl", visor_pbr_decl)
    write_decl(
        "models/customization/characters/doomslayer/hellwalker/1031/doomslayer_hellwalker_glass_bulb_1031.decl",
        "{\n"
        '\tinherit = "models/characters/doomslayer/1031/doomslayer_glass_bulb_1031";\n'
        "\tedit = {\n"
        "\t\tParms = {\n"
        "\t\t\tglassalbedo = {\n"
        "\t\t\t\tx = 0.18;\n"
        "\t\t\t\ty = 0.72;\n"
        "\t\t\t\tz = 1;\n"
        "\t\t\t\tw = 1;\n"
        "\t\t\t}\n"
        "\t\t\tglassalphamap = {\n"
        '\t\t\t\tfilePath = "textures/system/constant_color/alphamask_30.tga";\n'
        "\t\t\t}\n"
        "\t\t\tglassrefractionlength = -0.05;\n"
        "\t\t}\n"
        "\t}\n"
        "}\n",
    )

    # 3b) Shield materials (scale=8 matches HDR sweet spot with saturated electric-blue bloommask)
    hw_shield_alb = "models/customization/weapons/shield/hellwalker/shield_a_hellwalker.png" if shield_hw is not None else None
    hw_shield_e = "models/customization/weapons/shield/hellwalker/shield_a_hellwalker_e.png" if shield_e is not None else None
    hw_gold_shield_alb = "models/customization/weapons/shield/hellwalker_gold/shield_a_hellwalker_gold.png" if shield_hw_gold is not None else None
    write_decl(
        "models/customization/weapons/shield/hellwalker/shield_a_hellwalker.decl",
        make_mat_decl("art/weapons/shield/shield_a", hw_shield_e, hw_shield_alb, 8, True),
    )
    write_decl(
        "models/customization/weapons/shield/hellwalker_gold/shield_a_hellwalker_gold.decl",
        make_mat_decl("models/customization/weapons/shield/set_a/shield_a_set_a", hw_shield_e, hw_gold_shield_alb, 8, True),
    )

    # 3c) Olive Hellwalker armor materials (3P, 1P, bloody, acid — incl. real 1006 collar & 1016 boots/shins)
    alb_set = set(saved_by_kind["albedo"])
    def opt_alb(rel_img: str):
        if rel_img in alb_set:
            return rel_img[len("image/"):]
        return None

    hw_armor_defs = [
        ("1001", "doomslayer_hellwalker_torso_1001", "models/characters/doomslayer/1001/doomslayer_torso_1001",
         "models/customization/characters/doomslayer/hellwalker/1001/doomslayer_hellwalker_torso_1001_e.png",
         opt_alb("image/models/customization/characters/doomslayer/hellwalker/1001/doomslayer_hellwalker_torso_1001.png"), 7, True),
        ("1001", "doomslayer_hellwalker_bloody_torso_1001", "models/characters/doomslayer/1001/doomslayer_bloody_torso_1001",
         "models/customization/characters/doomslayer/hellwalker/1001/doomslayer_hellwalker_torso_1001_e.png", None, 6, True),
        ("1001", "doomslayer_hellwalker_1p_1001", "models/characters/doomslayer_1p/1001/doomslayer_1p_1001",
         "models/customization/characters/doomslayer/hellwalker/1001/doomslayer_hellwalker_torso_1001_e.png", None, 5, False),
        ("1002", "doomslayer_hellwalker_torso_1002", "models/characters/doomslayer/1002/doomslayer_torso_1002",
         "models/customization/characters/doomslayer/hellwalker/1002/doomslayer_hellwalker_torso_1002_e.png", None, 8, True),
        ("1002", "doomslayer_hellwalker_bloody_torso_1002", "models/characters/doomslayer/1002/doomslayer_bloody_torso_1002",
         "models/customization/characters/doomslayer/hellwalker/1002/doomslayer_hellwalker_torso_1002_e.png", None, 7, True),
        ("1002", "doomslayer_hellwalker_acid_torso_1002", "models/characters/doomslayer/1002/doomslayer_acid_torso_1002",
         "models/customization/characters/doomslayer/hellwalker/1002/doomslayer_hellwalker_torso_1002_e.png", None, 7, True),
        ("1002", "doomslayer_hellwalker_1p_1002", "models/characters/doomslayer_1p/1002/doomslayer_1p_1002",
         "models/customization/characters/doomslayer/hellwalker/1002/doomslayer_hellwalker_torso_1002_e.png", None, 6, False),
        ("1003", "doomslayer_hellwalker_torso_1003", "models/characters/doomslayer/1003/doomslayer_torso_1003",
         "models/customization/characters/doomslayer/hellwalker/1003/doomslayer_hellwalker_torso_1003_e.png", None, 7, True),
        ("1003", "doomslayer_hellwalker_bloody_torso_1003", "models/characters/doomslayer/1003/doomslayer_bloody_torso_1003",
         "models/customization/characters/doomslayer/hellwalker/1003/doomslayer_hellwalker_torso_1003_e.png", None, 6, True),
        ("1003", "doomslayer_hellwalker_acid_torso_1003", "models/characters/doomslayer/1003/doomslayer_acid_torso_1003",
         "models/customization/characters/doomslayer/hellwalker/1003/doomslayer_hellwalker_torso_1003_e.png", None, 6, True),
        ("1003", "doomslayer_hellwalker_1p_1003", "models/characters/doomslayer_1p/1003/doomslayer_1p_1003",
         "models/customization/characters/doomslayer/hellwalker/1003/doomslayer_hellwalker_torso_1003_e.png", None, 5, False),
        ("1004", "doomslayer_hellwalker_torso_1004", "models/characters/doomslayer/1004/doomslayer_torso_1004",
         "models/customization/characters/doomslayer/hellwalker/1004/doomslayer_hellwalker_torso_1004_e.png",
         opt_alb("image/models/customization/characters/doomslayer/hellwalker/1004/doomslayer_hellwalker_torso_1004.png"), 8, True),
        ("1004", "doomslayer_hellwalker_bloody_torso_1004", "models/characters/doomslayer/1004/doomslayer_bloody_torso_1004",
         "models/customization/characters/doomslayer/hellwalker/1004/doomslayer_hellwalker_torso_1004_e.png", None, 7, True),
        ("1004", "doomslayer_hellwalker_1p_1004", "models/characters/doomslayer_1p/1004/doomslayer_1p_1004",
         "models/customization/characters/doomslayer/hellwalker/1004/doomslayer_hellwalker_torso_1004_e.png",
         opt_alb("image/models/customization/characters/doomslayer/hellwalker/1004/doomslayer_hellwalker_torso_1004.png"), 6, False),
        ("1004", "doomslayer_hellwalker_1p_torso_1004", "models/characters/doomslayer_1p/1004/doomslayer_1p_torso_1004",
         "models/customization/characters/doomslayer/hellwalker/1004/doomslayer_hellwalker_torso_1004_e.png",
         opt_alb("image/models/customization/characters/doomslayer/hellwalker/1004/doomslayer_hellwalker_torso_1004.png"), 6, False),
        ("1005", "doomslayer_hellwalker_torso_1005", "models/characters/doomslayer/1005/doomslayer_torso_1005",
         "models/customization/characters/doomslayer/hellwalker/1005/doomslayer_hellwalker_torso_1005_e.png", None, 7, True),
        ("1005", "doomslayer_hellwalker_bloody_torso_1005", "models/characters/doomslayer/1005/doomslayer_bloody_torso_1005",
         "models/customization/characters/doomslayer/hellwalker/1005/doomslayer_hellwalker_torso_1005_e.png", None, 6, True),
        ("1005", "doomslayer_hellwalker_1p_1005", "models/characters/doomslayer_1p/1005/doomslayer_1p_1005",
         "models/customization/characters/doomslayer/hellwalker/1005/doomslayer_hellwalker_torso_1005_e.png", None, 5, False),
        ("1006", "doomslayer_hellwalker_torso_1006", "models/characters/doomslayer/1006/doomslayer_torso_1006",
         "models/customization/characters/doomslayer/hellwalker/1006/doomslayer_hellwalker_torso_1006_e.png", None, 8, True),
        ("1006", "doomslayer_hellwalker_bloody_torso_1006", "models/characters/doomslayer/1006/doomslayer_bloody_torso_1006",
         "models/customization/characters/doomslayer/hellwalker/1006/doomslayer_hellwalker_torso_1006_e.png", None, 7, True),
        ("1006", "doomslayer_hellwalker_acid_torso_1006", "models/characters/doomslayer/1006/doomslayer_acid_torso_1006",
         "models/customization/characters/doomslayer/hellwalker/1006/doomslayer_hellwalker_torso_1006_e.png", None, 7, True),
        ("1006", "doomslayer_hellwalker_1p_1006", "models/characters/doomslayer_1p/1006/doomslayer_1p_1006",
         "models/customization/characters/doomslayer/hellwalker/1006/doomslayer_hellwalker_torso_1006_e.png", None, 6, False),
        ("1006", "doomslayer_hellwalker_1p_torso_1006", "models/characters/doomslayer_1p/1006/doomslayer_1p_torso_1006",
         "models/customization/characters/doomslayer/hellwalker/1006/doomslayer_hellwalker_torso_1006_e.png", None, 6, False),
        ("1011", "doomslayer_hellwalker_arms_legs_1011", "models/characters/doomslayer/1011/doomslayer_arms_legs_1011",
         "models/customization/characters/doomslayer/hellwalker/1011/doomslayer_hellwalker_arms_legs_1011_e.png", None, 8, True),
        ("1011", "doomslayer_hellwalker_bloody_arms_legs_1011", "models/characters/doomslayer/1011/doomslayer_bloody_arms_legs_1011",
         "models/customization/characters/doomslayer/hellwalker/1011/doomslayer_hellwalker_arms_legs_1011_e.png", None, 7, True),
        ("1011", "doomslayer_hellwalker_1p_arms_legs_1011", "models/characters/doomslayer_1p/1011/doomslayer_1p_arms_legs_1011",
         "models/customization/characters/doomslayer/hellwalker/1011/doomslayer_hellwalker_arms_legs_1011_e.png", None, 6, False),
        ("1012", "doomslayer_hellwalker_arms_legs_1012", "models/characters/doomslayer/1012/doomslayer_arms_legs_1012",
         "models/customization/characters/doomslayer/hellwalker/1012/doomslayer_hellwalker_arms_legs_1012_e.png", None, 8, True),
        ("1012", "doomslayer_hellwalker_bloody_arms_legs_1012", "models/characters/doomslayer/1012/doomslayer_bloody_arms_legs_1012",
         "models/customization/characters/doomslayer/hellwalker/1012/doomslayer_hellwalker_arms_legs_1012_e.png", None, 7, True),
        ("1012", "doomslayer_hellwalker_1p_arms_legs_1012", "models/characters/doomslayer_1p/1012/doomslayer_1p_arms_legs_1012",
         "models/customization/characters/doomslayer/hellwalker/1012/doomslayer_hellwalker_arms_legs_1012_e.png", None, 6, False),
        ("1015", "doomslayer_hellwalker_arms_legs_1015", "models/characters/doomslayer/1015/doomslayer_arms_legs_1015",
         "models/customization/characters/doomslayer/hellwalker/1015/doomslayer_hellwalker_arms_legs_1015_e.png", None, 7, True),
        ("1015", "doomslayer_hellwalker_bloody_arms_legs_1015", "models/characters/doomslayer/1015/doomslayer_bloody_arms_legs_1015",
         "models/customization/characters/doomslayer/hellwalker/1015/doomslayer_hellwalker_arms_legs_1015_e.png", None, 6, True),
        ("1015", "doomslayer_hellwalker_1p_arms_legs_1015", "models/characters/doomslayer_1p/1015/doomslayer_1p_arms_legs_1015",
         "models/customization/characters/doomslayer/hellwalker/1015/doomslayer_hellwalker_arms_legs_1015_e.png", None, 5, False),
        ("1016", "doomslayer_hellwalker_arms_legs_1016", "models/characters/doomslayer/1016/doomslayer_arms_legs_1016",
         "models/customization/characters/doomslayer/hellwalker/1016/doomslayer_hellwalker_arms_legs_1016_e.png", None, 8, True),
        ("1016", "doomslayer_hellwalker_bloody_arms_legs_1016", "models/characters/doomslayer/1016/doomslayer_bloody_arms_legs_1016",
         "models/customization/characters/doomslayer/hellwalker/1016/doomslayer_hellwalker_arms_legs_1016_e.png", None, 7, True),
        ("1016", "doomslayer_hellwalker_1p_arms_legs_1016", "models/characters/doomslayer_1p/1016/doomslayer_1p_arms_legs_1016",
         "models/customization/characters/doomslayer/hellwalker/1016/doomslayer_hellwalker_arms_legs_1016_e.png", None, 6, False),
    ]
    for slot, stem, parent, bloom_fp, alb_fp, scale, no_inst in hw_armor_defs:
        write_decl(
            f"models/customization/characters/doomslayer/hellwalker/{slot}/{stem}.decl",
            make_mat_decl(parent, bloom_fp, alb_fp, scale, no_inst),
        )

    # 3d) Gold Hellwalker Dorado armor materials (inherit Conqueror set_a, add blue veins & cyan LEDs)
    gold_armor_defs = [
        ("1001", "doomslayer_hellwalker_gold_torso_1001", "models/customization/characters/doomslayer/set_a/1001/doomslayer_set_a_torso_1001",
         "models/customization/characters/doomslayer/hellwalker/1001/doomslayer_hellwalker_torso_1001_e.png",
         opt_alb("image/models/customization/characters/doomslayer/hellwalker_gold/1001/doomslayer_hellwalker_gold_torso_1001.png"), 7, True),
        ("1001", "doomslayer_hellwalker_gold_bloody_torso_1001", "models/customization/characters/doomslayer/set_a/1001/doomslayer_set_a_bloody_torso_1001",
         "models/customization/characters/doomslayer/hellwalker/1001/doomslayer_hellwalker_torso_1001_e.png", None, 6, True),
        ("1001", "doomslayer_hellwalker_gold_1p_1001", "models/customization/characters/doomslayer/set_a/1001/doomslayer_set_a_1p_1001",
         "models/customization/characters/doomslayer/hellwalker/1001/doomslayer_hellwalker_torso_1001_e.png", None, 5, False),
        ("1002", "doomslayer_hellwalker_gold_torso_1002", "models/customization/characters/doomslayer/set_a/1002/doomslayer_set_a_torso_1002",
         "models/customization/characters/doomslayer/hellwalker/1002/doomslayer_hellwalker_torso_1002_e.png", None, 8, True),
        ("1002", "doomslayer_hellwalker_gold_bloody_torso_1002", "models/customization/characters/doomslayer/set_a/1002/doomslayer_set_a_bloody_torso_1002",
         "models/customization/characters/doomslayer/hellwalker/1002/doomslayer_hellwalker_torso_1002_e.png", None, 7, True),
        ("1002", "doomslayer_hellwalker_gold_acid_torso_1002", "models/customization/characters/doomslayer/set_a/1002/doomslayer_set_a_acid_torso_1002",
         "models/customization/characters/doomslayer/hellwalker/1002/doomslayer_hellwalker_torso_1002_e.png", None, 7, True),
        ("1002", "doomslayer_hellwalker_gold_1p_1002", "models/customization/characters/doomslayer/set_a/1002/doomslayer_set_a_1p_1002",
         "models/customization/characters/doomslayer/hellwalker/1002/doomslayer_hellwalker_torso_1002_e.png", None, 6, False),
        ("1003", "doomslayer_hellwalker_gold_torso_1003", "models/customization/characters/doomslayer/set_a/1003/doomslayer_set_a_torso_1003",
         "models/customization/characters/doomslayer/hellwalker/1003/doomslayer_hellwalker_torso_1003_e.png", None, 7, True),
        ("1003", "doomslayer_hellwalker_gold_bloody_torso_1003", "models/customization/characters/doomslayer/set_a/1003/doomslayer_set_a_bloody_torso_1003",
         "models/customization/characters/doomslayer/hellwalker/1003/doomslayer_hellwalker_torso_1003_e.png", None, 6, True),
        ("1003", "doomslayer_hellwalker_gold_acid_torso_1003", "models/customization/characters/doomslayer/set_a/1003/doomslayer_set_a_acid_torso_1003",
         "models/customization/characters/doomslayer/hellwalker/1003/doomslayer_hellwalker_torso_1003_e.png", None, 6, True),
        ("1003", "doomslayer_hellwalker_gold_1p_1003", "models/customization/characters/doomslayer/set_a/1003/doomslayer_set_a_1p_1003",
         "models/customization/characters/doomslayer/hellwalker/1003/doomslayer_hellwalker_torso_1003_e.png", None, 5, False),
        ("1004", "doomslayer_hellwalker_gold_torso_1004", "models/customization/characters/doomslayer/set_a/1004/doomslayer_set_a_torso_1004",
         "models/customization/characters/doomslayer/hellwalker/1004/doomslayer_hellwalker_torso_1004_e.png",
         opt_alb("image/models/customization/characters/doomslayer/hellwalker_gold/1004/doomslayer_hellwalker_gold_torso_1004.png"), 8, True),
        ("1004", "doomslayer_hellwalker_gold_bloody_torso_1004", "models/customization/characters/doomslayer/set_a/1004/doomslayer_set_a_bloody_torso_1004",
         "models/customization/characters/doomslayer/hellwalker/1004/doomslayer_hellwalker_torso_1004_e.png", None, 7, True),
        ("1004", "doomslayer_hellwalker_gold_1p_1004", "models/customization/characters/doomslayer/set_a/1004/doomslayer_set_a_1p_1004",
         "models/customization/characters/doomslayer/hellwalker/1004/doomslayer_hellwalker_torso_1004_e.png",
         opt_alb("image/models/customization/characters/doomslayer/hellwalker_gold/1004/doomslayer_hellwalker_gold_torso_1004.png"), 6, False),
        ("1005", "doomslayer_hellwalker_gold_torso_1005", "models/customization/characters/doomslayer/set_a/1005/doomslayer_set_a_torso_1005",
         "models/customization/characters/doomslayer/hellwalker/1005/doomslayer_hellwalker_torso_1005_e.png", None, 7, True),
        ("1005", "doomslayer_hellwalker_gold_bloody_torso_1005", "models/customization/characters/doomslayer/set_a/1005/doomslayer_set_a_bloody_torso_1005",
         "models/customization/characters/doomslayer/hellwalker/1005/doomslayer_hellwalker_torso_1005_e.png", None, 6, True),
        ("1005", "doomslayer_hellwalker_gold_1p_1005", "models/customization/characters/doomslayer/set_a/1005/doomslayer_set_a_1p_1005",
         "models/customization/characters/doomslayer/hellwalker/1005/doomslayer_hellwalker_torso_1005_e.png", None, 5, False),
        ("1006", "doomslayer_hellwalker_gold_torso_1006", "models/customization/characters/doomslayer/set_a/1006/doomslayer_set_a_torso_1006",
         "models/customization/characters/doomslayer/hellwalker/1006/doomslayer_hellwalker_torso_1006_e.png", None, 8, True),
        ("1006", "doomslayer_hellwalker_gold_bloody_torso_1006", "models/customization/characters/doomslayer/set_a/1006/doomslayer_set_a_bloody_torso_1006",
         "models/customization/characters/doomslayer/hellwalker/1006/doomslayer_hellwalker_torso_1006_e.png", None, 7, True),
        ("1006", "doomslayer_hellwalker_gold_acid_torso_1006", "models/customization/characters/doomslayer/set_a/1006/doomslayer_set_a_acid_torso_1006",
         "models/customization/characters/doomslayer/hellwalker/1006/doomslayer_hellwalker_torso_1006_e.png", None, 7, True),
        ("1006", "doomslayer_hellwalker_gold_1p_1006", "models/customization/characters/doomslayer/set_a/1006/doomslayer_set_a_1p_1006",
         "models/customization/characters/doomslayer/hellwalker/1006/doomslayer_hellwalker_torso_1006_e.png", None, 6, False),
        ("1011", "doomslayer_hellwalker_gold_arms_legs_1011", "models/customization/characters/doomslayer/set_a/1011/doomslayer_set_a_arms_legs_1011",
         "models/customization/characters/doomslayer/hellwalker/1011/doomslayer_hellwalker_arms_legs_1011_e.png", None, 8, True),
        ("1011", "doomslayer_hellwalker_gold_bloody_arms_legs_1011", "models/customization/characters/doomslayer/set_a/1011/doomslayer_set_a_bloody_arms_legs_1011",
         "models/customization/characters/doomslayer/hellwalker/1011/doomslayer_hellwalker_arms_legs_1011_e.png", None, 7, True),
        ("1012", "doomslayer_hellwalker_gold_arms_legs_1012", "models/customization/characters/doomslayer/set_a/1012/doomslayer_set_a_arms_legs_1012",
         "models/customization/characters/doomslayer/hellwalker/1012/doomslayer_hellwalker_arms_legs_1012_e.png", None, 8, True),
        ("1012", "doomslayer_hellwalker_gold_bloody_arms_legs_1012", "models/customization/characters/doomslayer/set_a/1012/doomslayer_set_a_bloody_arms_legs_1012",
         "models/customization/characters/doomslayer/hellwalker/1012/doomslayer_hellwalker_arms_legs_1012_e.png", None, 7, True),
        ("1015", "doomslayer_hellwalker_gold_arms_legs_1015", "models/customization/characters/doomslayer/set_a/1015/doomslayer_set_a_arms_legs_1015",
         "models/customization/characters/doomslayer/hellwalker/1015/doomslayer_hellwalker_arms_legs_1015_e.png", None, 7, True),
        ("1015", "doomslayer_hellwalker_gold_bloody_arms_legs_1015", "models/customization/characters/doomslayer/set_a/1015/doomslayer_set_a_bloody_arms_legs_1015",
         "models/customization/characters/doomslayer/hellwalker/1015/doomslayer_hellwalker_arms_legs_1015_e.png", None, 6, True),
        ("1016", "doomslayer_hellwalker_gold_arms_legs_1016", "models/customization/characters/doomslayer/set_a/1016/doomslayer_set_a_arms_legs_1016",
         "models/customization/characters/doomslayer/hellwalker/1016/doomslayer_hellwalker_arms_legs_1016_e.png", None, 8, True),
        ("1016", "doomslayer_hellwalker_gold_bloody_arms_legs_1016", "models/customization/characters/doomslayer/set_a/1016/doomslayer_set_a_bloody_arms_legs_1016",
         "models/customization/characters/doomslayer/hellwalker/1016/doomslayer_hellwalker_arms_legs_1016_e.png", None, 7, True),
    ]
    for slot, stem, parent, bloom_fp, alb_fp, scale, no_inst in gold_armor_defs:
        write_decl(
            f"models/customization/characters/doomslayer/hellwalker_gold/{slot}/{stem}.decl",
            make_mat_decl(parent, bloom_fp, alb_fp, scale, no_inst),
        )

    alias_lines: list[str] = []
    for kind, suffix in (
        ("albedo", "$streamed$mtlkind=albedo"),
        ("specular", "$streamed$mtlkind=specular"),
        ("smoothness", "$streamed$mtlkind=smoothness"),
        ("normal", "$streamed$mtlkind=normal"),
        ("bloommask", "$bc1srgb$streamed$mtlkind=bloommask"),
    ):
        for rel in sorted(saved_by_kind[kind]):
            alias_lines.append(f'    "{rel}" = "{rel}{suffix}"')
    total_pngs = sum(len(v) for v in saved_by_kind.values())
    return alias_lines, total_pngs, decls_written


def recolor_particle_decl_to_blue_fire(decl_text: str) -> tuple[str, int]:
    """Recolor warm orange/red fire, glow, ember, and embedded light initialColor
    and colorGradient color blocks in a vanilla on_fire_*.decl into pure
    incandescent electric blue while keeping smoke and helper stages untouched."""
    replaced = 0

    def parse_rgb(body: str) -> tuple[float, float, float]:
        r_m = re.search(r"\br\s*=\s*([0-9eE.+\-]+)\s*;", body)
        g_m = re.search(r"\bg\s*=\s*([0-9eE.+\-]+)\s*;", body)
        b_m = re.search(r"\bb\s*=\s*([0-9eE.+\-]+)\s*;", body)
        r_val = float(r_m.group(1)) if r_m else 1.0
        g_val = float(g_m.group(1)) if g_m else 1.0
        b_val = float(b_m.group(1)) if b_m else 1.0
        return r_val, g_val, b_val

    def repl_initial(match: re.Match) -> str:
        nonlocal replaced
        indent = match.group(1)
        r_val, g_val, b_val = parse_rgb(match.group(2))

        if not (r_val > 0.70 and b_val < 0.35 and (r_val - b_val) > 0.45):
            return match.group(0)

        replaced += 1
        inner = indent + "\t"
        if g_val < 0.30:
            nr, ng, nb = "0.08", "0.56", "1"
        else:
            nr, ng, nb = "0.02", "0.44", "1"
        return (
            f"{indent}initialColor = {{\n"
            f"{inner}r = {nr};\n"
            f"{inner}g = {ng};\n"
            f"{inner}b = {nb};\n"
            f"{indent}}}"
        )

    out = re.sub(r"([ \t]*)initialColor\s*=\s*\{([^{}]*)\}", repl_initial, decl_text)

    def repl_implicit_item0_gradient(match: re.Match) -> str:
        nonlocal replaced
        pts_indent = match.group(1)
        item_indent = match.group(2)
        color_body = match.group(3)
        r_val, _g_val, b_val = parse_rgb(color_body)
        if not (r_val > 0.70 and (r_val - b_val) > 0.30):
            return match.group(0)

        replaced += 2
        c_indent = item_indent + "\t"
        v_indent = c_indent + "\t"
        return (
            f"{pts_indent}points = {{\n"
            f"{item_indent}num = 2;\n"
            f"{item_indent}item[0] = {{\n"
            f"{c_indent}color = {{\n"
            f"{v_indent}r = 0.22;\n"
            f"{v_indent}g = 0.84;\n"
            f"{v_indent}b = 1;\n"
            f"{c_indent}}}\n"
            f"{item_indent}}}\n"
            f"{item_indent}item[1] = {{\n"
            f"{c_indent}color = {{\n"
            f"{v_indent}r = 0.02;\n"
            f"{v_indent}g = 0.42;\n"
            f"{v_indent}b = 1;\n"
            f"{c_indent}}}\n"
            f"{c_indent}t = 1;\n"
            f"{item_indent}}}\n"
            f"{pts_indent}}}"
        )

    out = re.sub(
        r"([ \t]*)points\s*=\s*\{\s*\n"
        r"([ \t]*)num\s*=\s*2\s*;\s*\n"
        r"[ \t]*item\[1\]\s*=\s*\{\s*\n"
        r"[ \t]*color\s*=\s*\{([^{}]*)\}\s*\n"
        r"[ \t]*t\s*=\s*1\s*;\s*\n"
        r"[ \t]*\}\s*\n"
        r"[ \t]*\}",
        repl_implicit_item0_gradient,
        out,
    )

    def repl_gradient_color(match: re.Match) -> str:
        nonlocal replaced
        indent = match.group(1)
        body = match.group(2)
        if not re.search(r"\b[rgb]\s*=", body):
            return match.group(0)
        r_val, g_val, b_val = parse_rgb(body)
        if not (r_val > 0.70 and (r_val - b_val) > 0.30):
            return match.group(0)

        replaced += 1
        inner = indent + "\t"
        if g_val >= 0.60:
            nr, ng, nb = "0.32", "0.90", "1"
        else:
            nr, ng, nb = "0.03", "0.46", "1"
        return (
            f"{indent}color = {{\n"
            f"{inner}r = {nr};\n"
            f"{inner}g = {ng};\n"
            f"{inner}b = {nb};\n"
            f"{indent}}}"
        )

    if "colorGradient" in out:
        out = re.sub(r"([ \t]*)color\s*=\s*\{([^{}]*)\}", repl_gradient_color, out)

    return out, replaced


def ensure_infinite_particle_looping(decl_text: str) -> str:
    """Ensure every stage systemProperties block explicitly loops infinitely (cycles = 0;)."""
    def patch_sys_props(match: re.Match) -> str:
        blk = match.group(0)
        if re.search(r"\bcycles\s*=", blk):
            return re.sub(r"\bcycles\s*=\s*[0-9\-]+\s*;", "cycles = 0;", blk)
        em = re.search(r"^([ \t]*)(emissionTime|material)\s*=", blk, re.M)
        if em:
            ind = em.group(1)
            return blk[:em.start()] + f"{ind}cycles = 0;\n" + blk[em.start():]
        return blk

    result: list[str] = []
    pos = 0
    for m in re.finditer(r"systemProperties\s*=\s*\{", decl_text):
        result.append(decl_text[pos:m.start()])
        depth = 0
        end = m.end() - 1
        for j in range(m.end() - 1, len(decl_text)):
            ch = decl_text[j]
            if ch == "{":
                depth += 1
            elif ch == "}":
                depth -= 1
                if depth == 0:
                    end = j + 1
                    break
        blk = decl_text[m.start():end]
        patched = re.sub(r".*", patch_sys_props, blk, count=1, flags=re.S)
        result.append(patched)
        pos = end
    result.append(decl_text[pos:])
    return "".join(result)


def build_lightweight_skin_fire_decl(
    limb_xs_blue: str,
    ember_rate: int,
    fire_rate: int,
    cyl_r: float,
    cyl_h: float,
    fire_size: float,
    overbright: float = 8.0,
    ember_size: float = 0.012,
    gravity: float = -3.8,
    est_bounds: float = 0.60,
    fire_lifetime: float = 0.36,
    stretch: float = 2.4,
) -> str:
    """Tune an electric-blue on_fire_limb_xs decl into a bold, tight-hugging skin flame decl."""
    out = ensure_infinite_particle_looping(limb_xs_blue)
    # Replace the two cpuSpawnRate blocks in order: stage 0 = embers, stage 1 = fire_emitter_space1
    rates = iter([ember_rate, fire_rate])

    def repl_rate(m: re.Match) -> str:
        val = next(rates, None)
        if val is None:
            return m.group(0)
        return f"{m.group(1)}{val}{m.group(2)}"

    out = re.sub(
        r"(cpuSpawnRate\s*=\s*\{\s*\n[ \t]*baseValue\s*=\s*)[0-9eE.+\-]+(\s*;)",
        repl_rate,
        out,
    )
    # Tighten cylinder distribution radius & height on both stages to hug armor/rim
    out = re.sub(
        r"(size\[[01]\]\s*=\s*\{\s*\n[ \t]*baseValue\s*=\s*)[0-9eE.+\-]+(\s*;)",
        rf"\g<1>{cyl_r}\g<2>",
        out,
    )
    out = re.sub(
        r"(size\[2\]\s*=\s*\{\s*\n[ \t]*baseValue\s*=\s*)[0-9eE.+\-]+(\s*;)",
        rf"\g<1>{cyl_h}\g<2>",
        out,
    )
    # Slightly longer flame lifetime for fuller continuous tongues
    out = re.sub(
        r"(lifeTime\s*=\s*\{\s*\n[ \t]*baseValue\s*=\s*)0\.3[0-9]*(\s*;)",
        rf"\g<1>{fire_lifetime}\g<2>",
        out,
    )
    # Adjust stage 0 ember size (0.007) and stage 1 fire sprite size (0.15)
    out = re.sub(
        r"(size\s*=\s*\{\s*\n[ \t]*baseValue\s*=\s*)0\.007[0-9]*(\s*;)",
        rf"\g<1>{ember_size}\g<2>",
        out,
    )
    out = re.sub(
        r"(size\s*=\s*\{\s*\n[ \t]*baseValue\s*=\s*)0\.15[0-9]*(\s*;)",
        rf"\g<1>{fire_size}\g<2>",
        out,
    )
    # Boost flame brightness (linear ramp initialValue 2 -> overbright)
    out = re.sub(
        r"(overbright\s*=\s*\{\s*\n[ \t]*modifiers\s*=\s*\{\s*\n[ \t]*num\s*=\s*1\s*;\s*\n[ \t]*item\[0\]\s*=\s*\{\s*\n[ \t]*className\s*=\s*\"idParticleScalarModifierLinearRamp\"\s*;\s*\n[ \t]*object\s*=\s*\{\s*\n[ \t]*initialValue\s*=\s*)[0-9eE.+\-]+(\s*;)",
        rf"\g<1>{overbright}\g<2>",
        out,
    )
    # Tune flame gravity (negative = rises upward; gentler on shield rim ring)
    out = re.sub(
        r"(gravity\s*=\s*\{\s*\n[ \t]*gravity\s*=\s*)-3(\s*;)",
        rf"\g<1>{gravity}\g<2>",
        out,
    )
    # Stretch flame tongues along velocity
    out = re.sub(
        r"(stretch\s*=\s*\{\s*\n[ \t]*baseValue\s*=\s*)2(\s*;)",
        rf"\g<1>{stretch}\g<2>",
        out,
    )
    # Keep estSpawnbounds large enough so flames never frustum-cull up close or on shield rim
    out = re.sub(
        r"(estSpawnbounds\s*=\s*\{\s*\n[ \t]*b\s*=\s*\{\s*\n[ \t]*b\[0\]\s*=\s*\{\s*\n[ \t]*x\s*=\s*)-0\.3[0-9]*(\s*;\s*\n[ \t]*y\s*=\s*)-0\.3[0-9]*(\s*;\s*\n[ \t]*z\s*=\s*)-0\.3[0-9]*(\s*;\s*\n[ \t]*\}\s*\n[ \t]*b\[1\]\s*=\s*\{\s*\n[ \t]*x\s*=\s*)0\.3[0-9]*(\s*;\s*\n[ \t]*y\s*=\s*)0\.3[0-9]*(\s*;\s*\n[ \t]*z\s*=\s*)0\.3[0-9]*(\s*;)",
        rf"\g<1>{-est_bounds}\g<2>{-est_bounds}\g<3>{-est_bounds}\g<4>{est_bounds}\g<5>{est_bounds}\g<6>{est_bounds}\g<7>",
        out,
    )
    # Keep near-fade fully disabled so flames stay crisp in 3D Skin Viewer & 1P
    out = re.sub(r"\bnearFadeBeginDistance\s*=\s*[0-9eE.+\-]+\s*;", "nearFadeBeginDistance = 0;", out)
    out = re.sub(r"\bnearFadeEndDistance\s*=\s*[0-9eE.+\-]+\s*;", "nearFadeEndDistance = 0;", out)
    return out


def build_blue_arcs_decl(bfg_arcs_src: str) -> str:
    """Clone & recolor vanilla character/generic/bfg_arcs_s.decl into crisp, tight-hugging electric cyan-blue arcs."""
    out = bfg_arcs_src
    # Match looping emission duration to FX duration=7000ms
    out = re.sub(r"\bmaxSystemDuration\s*=\s*\d+\s*;", "maxSystemDuration = 7560;", out)
    # Keep arcs visible up close in 1P & 3D Skin Viewer
    out = re.sub(r"\bnearFadeBeginDistance\s*=\s*[0-9eE.+\-]+\s*;", "nearFadeBeginDistance = 0;", out)

    # Boost arc spawn rates so crackling bolts are consistently visible (stage 0: radial, stage 1: orb)
    arc_rates = iter([10, 14])

    def repl_arc_rate(m: re.Match) -> str:
        val = next(arc_rates, None)
        if val is None:
            return m.group(0)
        return f"{m.group(1)}{val}{m.group(2)}"

    out = re.sub(
        r"(cpuSpawnRate\s*=\s*\{\s*\n[ \t]*baseValue\s*=\s*)[0-9eE.+\-]+(\s*;)",
        repl_arc_rate,
        out,
    )
    # Larger arcs (0.10 -> 0.22) hugging the armor/shield tightly (box 0.30/0.5/0.5 -> 0.12/0.20/0.20)
    out = re.sub(
        r"(size\s*=\s*\{\s*\n[ \t]*baseValue\s*=\s*)0\.1[0-9]*(\s*;)",
        r"\g<1>0.22\g<2>",
        out,
    )
    out = re.sub(
        r"(size\[0\]\s*=\s*\{\s*\n[ \t]*baseValue\s*=\s*)0\.3[0-9]*(\s*;)",
        r"\g<1>0.12\g<2>",
        out,
    )
    out = re.sub(
        r"(size\[[12]\]\s*=\s*\{\s*\n[ \t]*baseValue\s*=\s*)0\.5(\s*;)",
        r"\g<1>0.20\g<2>",
        out,
    )

    # Ensure every systemProperties has cycles = 0, emissionTime = 7, emitter space, and emissive = 1
    def patch_arc_sys(m: re.Match) -> str:
        blk = m.group(0)
        mat_m = re.search(r"^([ \t]*)material\s*=", blk, re.M)
        if not mat_m:
            return blk
        ind = mat_m.group(1)
        ins = ""
        if "cycles" not in blk:
            ins += f"{ind}cycles = 0;\n"
        if "emissionTime" not in blk:
            ins += f"{ind}emissionTime = 7;\n"
        blk = blk[:mat_m.start()] + ins + blk[mat_m.start():]
        if "PSPACE_TYPE_EMITTER_SPACE" not in blk:
            end_brace = blk.rfind("}")
            blk = blk[:end_brace] + f'{ind}space = "PSPACE_TYPE_EMITTER_SPACE";\n{ind}emissive = 1;\n' + blk[end_brace:]
        return blk

    result: list[str] = []
    pos = 0
    for m in re.finditer(r"systemProperties\s*=\s*\{", out):
        result.append(out[pos:m.start()])
        depth = 0
        end = m.end() - 1
        for j in range(m.end() - 1, len(out)):
            if out[j] == "{":
                depth += 1
            elif out[j] == "}":
                depth -= 1
                if depth == 0:
                    end = j + 1
                    break
        result.append(patch_arc_sys(re.match(r".*", out[m.start():end], re.S)))
        pos = end
    result.append(out[pos:])
    out = "".join(result)

    # Inject bright electric cyan-blue initialColor inside each stage's color = { overbright = ... } block
    def inject_arc_color(m: re.Match) -> str:
        ind = m.group(1)
        inner = ind + "\t"
        c_ind = inner + "\t"
        v_ind = c_ind + "\t"
        return (
            f"{ind}color = {{\n"
            f"{inner}color = {{\n"
            f"{c_ind}initialColor = {{\n"
            f"{v_ind}r = 0.14;\n"
            f"{v_ind}g = 0.80;\n"
            f"{v_ind}b = 1;\n"
            f"{c_ind}}}\n"
            f"{inner}}}\n"
            f"{inner}overbright = {{\n"
            f"{c_ind}baseValue = 8;\n"
            f"{inner}}}"
        )

    out = re.sub(
        r"([ \t]*)color\s*=\s*\{\s*\n[ \t]*overbright\s*=\s*\{\s*\n[ \t]*baseValue\s*=\s*[0-9eE.+\-]+\s*;\s*\n[ \t]*\}",
        inject_arc_color,
        out,
    )
    return out


def discover_common_resource_archives(base_dir: str) -> list[str]:
    """Return vanilla common*.resources filenames ordered by engine precedence (highest first).

    Reads base/packagemapspec.json (map 'common' -> mapFileRefs, then files list) so Update 5+
    where common_patch1.resources overrides common_patch2.resources is always respected, while
    strictly ignoring any modarchives/ or *_mod.resources entries.
    """
    vanilla_re = re.compile(r"^common(?:_patch\d+)?\.resources$", re.IGNORECASE)
    ordered: list[str] = []
    seen: set[str] = set()

    def add_if_valid(name: str):
        norm = name.replace("\\", "/")
        if "/" in norm:
            return
        if not vanilla_re.match(norm):
            return
        key = norm.lower()
        if key in seen:
            return
        if os.path.isfile(os.path.join(base_dir, norm)):
            seen.add(key)
            ordered.append(norm)

    spec_path = os.path.join(base_dir, "packagemapspec.json")
    if os.path.isfile(spec_path):
        try:
            with open(spec_path, "r", encoding="utf-8", errors="replace") as f:
                spec = json.load(f)
            files = [e.get("name", "") for e in spec.get("files", []) if isinstance(e, dict)]
            maps = spec.get("maps", [])
            common_idx = next(
                (i for i, m in enumerate(maps) if isinstance(m, dict) and m.get("name") == "common"),
                None,
            )
            if common_idx is not None:
                for ref in spec.get("mapFileRefs", []):
                    if isinstance(ref, dict) and ref.get("map") == common_idx:
                        fi = ref.get("file")
                        if isinstance(fi, int) and 0 <= fi < len(files):
                            add_if_valid(files[fi])
            for fname in files:
                add_if_valid(fname)
        except Exception:
            pass

    # Disk fallback for any remaining vanilla common*.resources (newest patch first, common.resources last)
    disk_patches: list[tuple[float, str]] = []
    has_base_common = False
    try:
        for fname in os.listdir(base_dir):
            if not vanilla_re.match(fname):
                continue
            if fname.lower() == "common.resources":
                has_base_common = True
                continue
            full = os.path.join(base_dir, fname)
            if os.path.isfile(full):
                disk_patches.append((os.path.getmtime(full), fname))
    except OSError:
        pass
    disk_patches.sort(key=lambda item: (-item[0], item[1].lower()))
    for _mt, fname in disk_patches:
        add_if_valid(fname)
    if has_base_common:
        add_if_valid("common.resources")
    return ordered


def extract_latest_vanilla_texts(
    base_dir: str,
    archives: list[str],
    asset_paths: set[str],
    oo2,
) -> tuple[dict[str, str], dict[str, str]]:
    """Extract UTF-8 text decls from the highest-precedence vanilla archive containing each path."""
    texts: dict[str, str] = {}
    sources: dict[str, str] = {}
    for res_name in archives:
        remaining = {p for p in asset_paths if p not in texts}
        if not remaining:
            break
        rp = os.path.join(base_dir, res_name)
        if not os.path.isfile(rp):
            continue
        fetched = read_vanilla_bims(rp, remaining, oo2)
        for asset_path, raw_bytes in fetched.items():
            texts[asset_path] = raw_bytes.decode("utf-8", "replace").replace("\r\n", "\n")
            sources[asset_path] = res_name
    return texts, sources


def _find_matching_brace(text: str, open_idx: int) -> int:
    """Return index of matching '}' for text[open_idx] == '{', respecting strings and <%...%>."""
    if open_idx < 0 or open_idx >= len(text) or text[open_idx] != "{":
        raise ValueError("Expected '{' at open_idx")
    depth = 0
    i = open_idx
    n = len(text)
    in_str = False
    while i < n:
        ch = text[i]
        if in_str:
            if ch == "\\" and i + 1 < n:
                i += 2
                continue
            if ch == '"':
                in_str = False
            i += 1
            continue
        if ch == '"':
            in_str = True
            i += 1
            continue
        if ch == "<" and i + 1 < n and text[i + 1] == "%":
            end_tok = text.find("%>", i + 2)
            if end_tok == -1:
                raise ValueError("Unterminated <%...%> literal")
            i = end_tok + 2
            continue
        if ch == "{":
            depth += 1
        elif ch == "}":
            depth -= 1
            if depth == 0:
                return i
        i += 1
    raise ValueError("Unbalanced '{' in decl text")


def _assert_balanced_braces(text: str, label: str):
    opens = text.count("{")
    closes = text.count("}")
    if opens != closes or opens == 0:
        raise RuntimeError(f"{label}: unbalanced braces ({opens} open vs {closes} close)")


def patch_main_menu_decl(vanilla_text: str) -> str:
    """Inject Hellwalker's 3 custom screens into titanScreens = { ... } in alphabetical order."""
    m = re.search(r"([ \t]*)titanScreens\s*=\s*\{", vanilla_text)
    if not m:
        raise RuntimeError("main_menu.decl: titanScreens block not found")
    open_idx = m.end() - 1
    close_idx = _find_matching_brace(vanilla_text, open_idx)
    block = vanilla_text[open_idx + 1:close_idx]

    entry_indent = m.group(1) + "\t"
    indent_m = re.search(r"^([ \t]*)\"[^\"]+\"\s*=", block, re.M)
    if indent_m:
        entry_indent = indent_m.group(1)

    lines = block.splitlines(keepends=True)
    additions = [
        ("campaign_difficulty_purga", "main_menu/campaign_difficulty_purga"),
        ("campaign_saveslots_extra", "main_menu/campaign_saveslots_extra"),
        ("hellwalker_mods", "main_menu/hellwalker_mods"),
    ]
    entry_re = re.compile(r'^[ \t]*"([^"]+)"\s*=')
    for key, target in additions:
        if any((em := entry_re.match(ln)) and em.group(1) == key for ln in lines):
            continue
        new_line = f'{entry_indent}"{key}" = "{target}";\n'
        insert_at = len(lines)
        for idx, ln in enumerate(lines):
            em = entry_re.match(ln)
            if em and em.group(1) > key:
                insert_at = idx
                break
        else:
            # Insert before trailing indentation-only line preceding '}'
            if lines and lines[-1].strip() == "":
                insert_at = len(lines) - 1
        lines.insert(insert_at, new_line)

    out = vanilla_text[:open_idx + 1] + "".join(lines) + vanilla_text[close_idx:]
    _assert_balanced_braces(out, "main_menu.decl")
    for key, target in additions:
        if f'"{key}" = "{target}";' not in out:
            raise RuntimeError(f"main_menu.decl: failed to inject {key}")
    return out


def patch_mainmenu_extras_decl(vanilla_text: str) -> str:
    """Append Mods and Rocola buttons to navItems = { ... } in mainmenu_extras.decl."""
    m = re.search(r"([ \t]*)navItems\s*=\s*\{", vanilla_text)
    if not m:
        raise RuntimeError("mainmenu_extras.decl: navItems block not found")
    open_idx = m.end() - 1
    close_idx = _find_matching_brace(vanilla_text, open_idx)
    block = vanilla_text[open_idx + 1:close_idx]

    num_m = re.search(r"^([ \t]*)num\s*=\s*(\d+)\s*;", block, re.M)
    if not num_m:
        raise RuntimeError("mainmenu_extras.decl: navItems num not found")
    ind = num_m.group(1)
    cur_num = int(num_m.group(2))
    existing_indices = [int(x) for x in re.findall(r"^[ \t]*item\[(\d+)\]\s*=", block, re.M)]
    next_idx = max([cur_num] + [i + 1 for i in existing_indices])

    appended: list[str] = []
    if '"ui/mainmenu/mods_title"' not in block:
        appended.append(
            f"{ind}item[{next_idx}] = {{\n"
            f"{ind}\tnavItem = {{\n"
            f'{ind}\t\twidget = "ui/elements/button_common";\n'
            f"{ind}\t\tmodel = {{\n"
            f'{ind}\t\t\tclassName = "idUIWidgetModel_Button";\n'
            f"{ind}\t\t\tobject = {{\n"
            f'{ind}\t\t\t\tlabel = "ui/mainmenu/mods_title";\n'
            f"{ind}\t\t\t\tpressCommand = {{\n"
            f"{ind}\t\t\t\t\tcommand = {{\n"
            f'{ind}\t\t\t\t\t\tclassName = "idUICommand_GoToScreen";\n'
            f"{ind}\t\t\t\t\t\tobject = {{\n"
            f'{ind}\t\t\t\t\t\t\tscreen = "hellwalker_mods";\n'
            f"{ind}\t\t\t\t\t\t}}\n"
            f"{ind}\t\t\t\t\t}}\n"
            f"{ind}\t\t\t\t}}\n"
            f"{ind}\t\t\t}}\n"
            f"{ind}\t\t}}\n"
            f"{ind}\t}}\n"
            f"{ind}}}\n"
        )
        next_idx += 1

    if '"ui/mainmenu/rocola_title"' not in block:
        appended.append(
            f"{ind}item[{next_idx}] = {{\n"
            f"{ind}\tnavItem = {{\n"
            f'{ind}\t\twidget = "ui/elements/button_common";\n'
            f"{ind}\t\tmodel = {{\n"
            f'{ind}\t\t\tclassName = "idUIWidgetModel_Button";\n'
            f"{ind}\t\t\tobject = {{\n"
            f'{ind}\t\t\t\tlabel = "ui/mainmenu/rocola_title";\n'
            f"{ind}\t\t\t\tpressCommand = {{\n"
            f"{ind}\t\t\t\t\tcommand = {{\n"
            f'{ind}\t\t\t\t\t\tclassName = "idUICommand_CampaignSetDifficulty";\n'
            f"{ind}\t\t\t\t\t\tobject = {{\n"
            f'{ind}\t\t\t\t\t\t\tdifficulty = "DIFFICULTY_NONE";\n'
            f"{ind}\t\t\t\t\t\t}}\n"
            f"{ind}\t\t\t\t\t}}\n"
            f"{ind}\t\t\t\t}}\n"
            f"{ind}\t\t\t}}\n"
            f"{ind}\t\t}}\n"
            f"{ind}\t}}\n"
            f"{ind}}}\n"
        )
        next_idx += 1

    if appended:
        patched_block = block[:num_m.start()] + f"{ind}num = {next_idx};" + block[num_m.end():]
        last_nl = patched_block.rfind("\n")
        if last_nl != -1:
            patched_block = patched_block[:last_nl + 1] + "".join(appended) + patched_block[last_nl + 1:]
        else:
            patched_block = patched_block + "\n" + "".join(appended)
    else:
        patched_block = block

    out = vanilla_text[:open_idx + 1] + patched_block + vanilla_text[close_idx:]
    _assert_balanced_braces(out, "mainmenu_extras.decl")
    if '"ui/mainmenu/mods_title"' not in out or '"ui/mainmenu/rocola_title"' not in out:
        raise RuntimeError("mainmenu_extras.decl: failed to inject Extras navItems")
    return out


def patch_campaign_saveslots_decl(vanilla_text: str) -> str:
    """Inject UI_EVENT_MENU_ACTION_2 command & descriptor for extra campaign save slots (4-6)."""
    out = vanilla_text

    # 1) eventCommands -> UI_EVENT_MENU_ACTION_2
    cmd_m = re.search(r"^([ \t]*)eventCommands\s*=\s*\{", out, re.M)
    if cmd_m:
        cmd_open = cmd_m.end() - 1
        cmd_close = _find_matching_brace(out, cmd_open)
        cmd_block = out[cmd_open + 1:cmd_close]
        if '"UI_EVENT_MENU_ACTION_2"' not in cmd_block:
            ind = cmd_m.group(1)
            entry = (
                f'\n{ind}\t"UI_EVENT_MENU_ACTION_2" = {{\n'
                f"{ind}\t\tcommand = {{\n"
                f'{ind}\t\t\tclassName = "idUICommand_GoToScreen";\n'
                f"{ind}\t\t\tobject = {{\n"
                f'{ind}\t\t\t\tscreen = "campaign_saveslots_extra";\n'
                f'{ind}\t\t\t\ttransitionType = "MENU_TRANSITION_LATERAL";\n'
                f"{ind}\t\t\t}}\n"
                f"{ind}\t\t}}\n"
                f"{ind}\t}}"
            )
            out = out[:cmd_open + 1] + entry + out[cmd_open + 1:]
    else:
        desc_anchor = re.search(r"^([ \t]*)eventDescriptors\s*=\s*\{", out, re.M)
        if not desc_anchor:
            raise RuntimeError("mainmenu_campaign_saveslots.decl: eventDescriptors block not found")
        ind = desc_anchor.group(1)
        cmd_block_txt = (
            f"{ind}eventCommands = {{\n"
            f'{ind}\t"UI_EVENT_MENU_ACTION_2" = {{\n'
            f"{ind}\t\tcommand = {{\n"
            f'{ind}\t\t\tclassName = "idUICommand_GoToScreen";\n'
            f"{ind}\t\t\tobject = {{\n"
            f'{ind}\t\t\t\tscreen = "campaign_saveslots_extra";\n'
            f'{ind}\t\t\t\ttransitionType = "MENU_TRANSITION_LATERAL";\n'
            f"{ind}\t\t\t}}\n"
            f"{ind}\t\t}}\n"
            f"{ind}\t}}\n"
            f"{ind}}}\n"
        )
        out = out[:desc_anchor.start()] + cmd_block_txt + out[desc_anchor.start():]

    # 2) eventDescriptors -> UI_EVENT_MENU_ACTION_2
    desc_m = re.search(r"^([ \t]*)eventDescriptors\s*=\s*\{", out, re.M)
    if not desc_m:
        raise RuntimeError("mainmenu_campaign_saveslots.decl: eventDescriptors block not found")
    desc_open = desc_m.end() - 1
    desc_close = _find_matching_brace(out, desc_open)
    desc_block = out[desc_open + 1:desc_close]
    if '"UI_EVENT_MENU_ACTION_2"' not in desc_block:
        ind = desc_m.group(1)
        desc_entry = (
            f'\n{ind}\t"UI_EVENT_MENU_ACTION_2" = {{\n'
            f'{ind}\t\tevent = "UI_EVENT_MENU_ACTION_2";\n'
            f'{ind}\t\tdisplayName = "ui/mainmenu/campaign_extra_slots_tab";\n'
            f"{ind}\t\tpriority = 299;\n"
            f"{ind}\t}}"
        )
        out = out[:desc_open + 1] + desc_entry + out[desc_open + 1:]

    _assert_balanced_braces(out, "mainmenu_campaign_saveslots.decl")
    if '"campaign_saveslots_extra"' not in out or '"ui/mainmenu/campaign_extra_slots_tab"' not in out:
        raise RuntimeError("mainmenu_campaign_saveslots.decl: failed to inject extra slots event")
    return out


def patch_campaign_difficulty_presets_shape_decl(vanilla_text: str) -> str:
    """Redirect campaign_difficulty_presets_shape rootWidget to our vanilla+Purga tabbed wrapper."""
    pattern = r'(\brootWidget\s*=\s*")ui/screens/mainmenu_campaign_difficulty/mainmenu_campaign_difficulty_presets("\s*;)'
    out, n = re.subn(
        pattern,
        r'\g<1>ui/screens/mainmenu_campaign_difficulty/mainmenu_campaign_difficulty_presets_vanilla\g<2>',
        vanilla_text,
    )
    if n == 0:
        raise RuntimeError("campaign_difficulty_presets_shape.decl: vanilla rootWidget not found")
    _assert_balanced_braces(out, "campaign_difficulty_presets_shape.decl")
    return out


def patch_intro_logo_decl(vanilla_text: str, label: str) -> str:
    """Patch a startup logo fixed-time screen decl to skip directly to start/legal."""
    out = vanilla_text
    replacements = [
        (r"(\bduration\s*=\s*)[0-9eE.+\-]+(\s*;)", r"\g<1>1\g<2>", True),
        (r'(\bfirstLaunchTargetScreen\s*=\s*")[^"]*("\s*;)', r'\g<1>auto_save_info\g<2>', True),
        (r'(\btosServiceTarr?getScreen\s*=\s*")[^"]*("\s*;)', r'\g<1>legal\g<2>', True),
        (r'(\bgeneralLaunchTargetScreen\s*=\s*")[^"]*("\s*;)', r'\g<1>start\g<2>', True),
        (r'(\bnonLaunchTarget\s*=\s*")[^"]*("\s*;)', r'\g<1>start\g<2>', True),
    ]
    for pattern, repl, required in replacements:
        out, n = re.subn(pattern, repl, out)
        if required and n == 0:
            raise RuntimeError(f"{label}: expected field matching {pattern} not found")
    _assert_balanced_braces(out, label)
    return out


def generate_patched_ui_decls(
    base_dir: str,
    archives: list[str],
    out_mod_dir: str,
    skip_intro_out_dir: str,
    oo2,
) -> tuple[int, int]:
    """Dynamically extract & patch the 5 vanilla-overriding UI decls locally from the player's install.

    Writes 3 always-active UI patches into HellwalkerPurgaArt/decls/ and 2 toggleable SkipIntro
    patches into HellwalkerSkipIntro/decls/ (with its own darkagesmod.txt, loadPriority = 2).
    """
    ui_specs = [
        (
            "generated/decls/menu/main_menu.decl",
            os.path.join("decls", "menu", "main_menu.decl"),
            patch_main_menu_decl,
        ),
        (
            "generated/decls/uiwidget/ui/screens/mainmenu_extras/mainmenu_extras.decl",
            os.path.join("decls", "uiwidget", "ui", "screens", "mainmenu_extras", "mainmenu_extras.decl"),
            patch_mainmenu_extras_decl,
        ),
        (
            "generated/decls/uiwidget/screens/mainmenu_campaign_saveslots/mainmenu_campaign_saveslots.decl",
            os.path.join("decls", "uiwidget", "screens", "mainmenu_campaign_saveslots", "mainmenu_campaign_saveslots.decl"),
            patch_campaign_saveslots_decl,
        ),
        (
            "generated/decls/menuelement/main_menu/campaign_difficulty_presets_shape.decl",
            os.path.join("decls", "menuelement", "main_menu", "campaign_difficulty_presets_shape.decl"),
            patch_campaign_difficulty_presets_shape_decl,
        ),
    ]
    skip_specs = [
        (
            "generated/decls/uiwidget/ui/screens/menu_bethesda_logo.decl",
            os.path.join("decls", "uiwidget", "ui", "screens", "menu_bethesda_logo.decl"),
            "menu_bethesda_logo.decl",
        ),
        (
            "generated/decls/uiwidget/ui/screens/menu_id_logo.decl",
            os.path.join("decls", "uiwidget", "ui", "screens", "menu_id_logo.decl"),
            "menu_id_logo.decl",
        ),
    ]

    all_assets = {spec[0] for spec in ui_specs} | {spec[0] for spec in skip_specs}
    vanilla_texts, _sources = extract_latest_vanilla_texts(base_dir, archives, all_assets, oo2)

    ui_written = 0
    for asset_path, rel_out, patch_fn in ui_specs:
        src = vanilla_texts.get(asset_path)
        if src is None:
            raise RuntimeError(f"Vanilla UI decl not found in {archives}: {asset_path}")
        patched = patch_fn(src)
        dest = os.path.join(out_mod_dir, rel_out)
        os.makedirs(os.path.dirname(dest), exist_ok=True)
        with open(dest, "w", encoding="utf-8", newline="\n") as f:
            f.write(patched)
        ui_written += 1

    skip_written = 0
    os.makedirs(skip_intro_out_dir, exist_ok=True)
    for asset_path, rel_out, label in skip_specs:
        src = vanilla_texts.get(asset_path)
        if src is None:
            raise RuntimeError(f"Vanilla intro logo decl not found in {archives}: {asset_path}")
        patched = patch_intro_logo_decl(src, label)
        dest = os.path.join(skip_intro_out_dir, rel_out)
        os.makedirs(os.path.dirname(dest), exist_ok=True)
        with open(dest, "w", encoding="utf-8", newline="\n") as f:
            f.write(patched)
        skip_written += 1

    skip_manifest = (
        "modinfo = {\n"
        '    name = "HellwalkerSkipIntro"\n'
        '    game = "Doom The Dark Ages"\n'
        '    author = "HellwalkerX"\n'
        '    description = "Locally patched startup logo skip decls (active when SkipIntro is enabled)"\n'
        '    version = "4.0"\n'
        "    loadPriority = 2\n"
        "    requiredVersion = 1\n"
        "}\n"
    )
    with open(os.path.join(skip_intro_out_dir, "darkagesmod.txt"), "w", encoding="ascii", newline="\n") as f:
        f.write(skip_manifest)

    return ui_written, skip_written


def generate_blue_fire_decls(base_dir: str, archives: list[str], out_mod_dir: str, oo2) -> int:
    wanted = {
        f"generated/decls/particle/character/generic/{stem}.decl": stem
        for stem in BLUE_FIRE_STEMS
    }
    wanted["generated/decls/particle/character/generic/bfg_arcs_s.decl"] = "bfg_arcs_s"
    fetched_texts, _sources = extract_latest_vanilla_texts(base_dir, archives, set(wanted.keys()), oo2)
    raw_by_stem: dict[str, str] = {
        wanted[asset_path]: txt for asset_path, txt in fetched_texts.items()
    }

    out_dir = os.path.join(out_mod_dir, "decls", "particle", "character", "generic")
    os.makedirs(out_dir, exist_ok=True)
    written = 0
    limb_xs_blue = None
    for stem in BLUE_FIRE_STEMS:
        src = raw_by_stem.get(stem)
        if not src:
            continue
        blue_txt, count = recolor_particle_decl_to_blue_fire(src)
        if stem in ("on_fire_limb_xs", "on_fire_limb_s"):
            blue_txt = ensure_infinite_particle_looping(blue_txt)
        if count <= 0 or blue_txt.count("{") != blue_txt.count("}"):
            continue
        if stem == "on_fire_limb_xs":
            limb_xs_blue = blue_txt
        blue_stem = stem.replace("on_fire_", "hellwalker_blue_fire_", 1)
        out_path = os.path.join(out_dir, f"{blue_stem}.decl")
        with open(out_path, "w", encoding="utf-8", newline="\n") as f:
            f.write(blue_txt)
        written += 1

    # 4 bold, tight-hugging cosmetic skin particle decls (boots/shins, forearms/collar, 360-deg shield rim ring, arcs)
    if limb_xs_blue:
        skin_flame = build_lightweight_skin_fire_decl(
            limb_xs_blue,
            ember_rate=28,
            fire_rate=80,
            cyl_r=0.088,
            cyl_h=0.26,
            fire_size=0.28,
            overbright=8.0,
            ember_size=0.012,
            gravity=-3.8,
            est_bounds=0.60,
            fire_lifetime=0.36,
            stretch=2.4,
        )
        skin_small = build_lightweight_skin_fire_decl(
            limb_xs_blue,
            ember_rate=20,
            fire_rate=55,
            cyl_r=0.062,
            cyl_h=0.22,
            fire_size=0.22,
            overbright=7.5,
            ember_size=0.010,
            gravity=-3.2,
            est_bounds=0.55,
            fire_lifetime=0.32,
            stretch=2.2,
        )
        shield_rim = build_lightweight_skin_fire_decl(
            limb_xs_blue,
            ember_rate=34,
            fire_rate=110,
            cyl_r=0.305,
            cyl_h=0.035,
            fire_size=0.21,
            overbright=7.5,
            ember_size=0.011,
            gravity=-1.5,
            est_bounds=0.55,
            fire_lifetime=0.30,
            stretch=2.0,
        )
        for fname, txt in (
            ("hellwalker_blue_fire_skin_flame.decl", skin_flame),
            ("hellwalker_blue_fire_skin_small.decl", skin_small),
            ("hellwalker_blue_fire_shield_rim.decl", shield_rim),
        ):
            if txt.count("{") == txt.count("}"):
                with open(os.path.join(out_dir, fname), "w", encoding="utf-8", newline="\n") as f:
                    f.write(txt)
                written += 1

    bfg_src = raw_by_stem.get("bfg_arcs_s")
    if bfg_src:
        arcs_txt = build_blue_arcs_decl(bfg_src)
        if arcs_txt.count("{") == arcs_txt.count("}"):
            with open(os.path.join(out_dir, "hellwalker_blue_arcs_s.decl"), "w", encoding="utf-8", newline="\n") as f:
                f.write(arcs_txt)
            written += 1

    return written


def write_mod_package(
    out_mod_dir: str,
    purga_base_img,
    purga_eyes_img,
    juicio_base_img,
    juicio_eyes_img,
    extra_aliases: list[str],
    source_mode: str,
    stamp_info: dict,
):
    from PIL import Image

    img_dir = os.path.join(out_mod_dir, "image", "textures", "ui", "menus")
    os.makedirs(img_dir, exist_ok=True)

    aliases: list[str] = []

    def emit_ui(rel: str, img_arr):
        fname = os.path.basename(rel)
        path = os.path.join(img_dir, fname)
        if img_arr is not None:
            Image.fromarray(img_arr, mode="RGBA").save(path, format="PNG")
            aliases.append(f'    "{rel}" = "{rel}$bc7$streamed$mtlkind=ui"')
        elif os.path.isfile(path):
            try:
                os.remove(path)
            except OSError:
                pass

    emit_ui(PURGA_BASE_REL, purga_base_img)
    emit_ui(PURGA_EYES_REL, purga_eyes_img)
    emit_ui(JUICIO_BASE_REL, juicio_base_img)
    emit_ui(JUICIO_EYES_REL, juicio_eyes_img)
    aliases.extend(extra_aliases)

    manifest_path = os.path.join(out_mod_dir, "darkagesmod.txt")
    manifest = (
        "modinfo = {\n"
        '    name = "HellwalkerPurgaArt"\n'
        '    game = "Doom The Dark Ages"\n'
        '    author = "HellwalkerX"\n'
        '    description = "Locally generated Purga / Juicio Final skull artwork and unlockable Slayer skins"\n'
        '    version = "4.0"\n'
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
    parser = argparse.ArgumentParser(description="Generate local Purga, Juicio Final, Slayer skin art, and UI decl patches.")
    parser.add_argument("--game-dir", required=True, help="Path to DOOMTheDarkAges root directory")
    parser.add_argument("--tools-dir", required=True, help="Path to SurvivalShield tools directory")
    parser.add_argument("--out-dir", required=True, help="Output virtual mod directory under AppData")
    parser.add_argument(
        "--skip-intro-dir",
        default="",
        help="Output virtual mod directory for toggleable SkipIntro logo patches (default: sibling HellwalkerSkipIntro)",
    )
    parser.add_argument("--force", action="store_true", help="Force regeneration even if cached")
    args = parser.parse_args()

    skip_intro_dir = args.skip_intro_dir or os.path.join(
        os.path.dirname(os.path.abspath(args.out_dir)),
        "HellwalkerSkipIntro",
    )

    base_dir = os.path.join(args.game_dir, "base")
    common_res = os.path.join(base_dir, "common.resources")
    if not os.path.isfile(common_res):
        print(f"[purga-art] ERROR: common.resources not found at '{common_res}'", file=sys.stderr)
        return 1

    common_archives = discover_common_resource_archives(base_dir)
    if not common_archives:
        print(f"[purga-art] ERROR: no vanilla common*.resources found in '{base_dir}'", file=sys.stderr)
        return 1

    archive_sig = []
    for cname in common_archives:
        st = os.stat(os.path.join(base_dir, cname))
        archive_sig.append([cname, st.st_size, int(st.st_mtime)])
    wh_res = os.path.join(base_dir, "warehouse.resources")
    wh_size = os.stat(wh_res).st_size if os.path.isfile(wh_res) else 0

    expected_stamp = {
        "generatorVersion": GENERATOR_VERSION,
        "outputPurgaBaseAsset": PURGA_BASE_REL,
        "outputJuicioBaseAsset": JUICIO_BASE_REL,
        "blueFireDeclCount": len(BLUE_FIRE_STEMS) + 4,
        "uiDeclCount": 4,
        "skipIntroDeclCount": 2,
        "commonArchives": archive_sig,
        "warehouseResSize": wh_size,
    }

    stamp_path = os.path.join(os.path.dirname(os.path.abspath(args.out_dir)), "purga_art_stamp.json")
    required_files = [
        os.path.join(args.out_dir, PURGA_BASE_REL.replace("/", os.sep)),
        os.path.join(args.out_dir, PURGA_EYES_REL.replace("/", os.sep)),
        os.path.join(args.out_dir, JUICIO_BASE_REL.replace("/", os.sep)),
        os.path.join(args.out_dir, JUICIO_EYES_REL.replace("/", os.sep)),
        os.path.join(args.out_dir, SHIELD_HW_REL.replace("/", os.sep)),
        os.path.join(args.out_dir, SHIELD_HW_GOLD_REL.replace("/", os.sep)),
        os.path.join(args.out_dir, SHIELD_HW_E_REL.replace("/", os.sep)),
        os.path.join(args.out_dir, "image", "models", "customization", "characters", "doomslayer", "hellwalker", "1031", "doomslayer_hellwalker_glass_1031.png"),
        os.path.join(args.out_dir, "image", "models", "customization", "characters", "doomslayer", "hellwalker", "1031", "doomslayer_hellwalker_glass_1031_e.png"),
        os.path.join(args.out_dir, "image", "models", "customization", "characters", "doomslayer", "hellwalker", "1006", "doomslayer_hellwalker_torso_1006_e.png"),
        os.path.join(args.out_dir, "image", "models", "customization", "characters", "doomslayer", "hellwalker", "1016", "doomslayer_hellwalker_arms_legs_1016_e.png"),
        os.path.join(args.out_dir, "decls", "particle", "character", "generic", "hellwalker_blue_fire_fully_torso_s.decl"),
        os.path.join(args.out_dir, "decls", "particle", "character", "generic", "hellwalker_blue_fire_limb_xs.decl"),
        os.path.join(args.out_dir, "decls", "particle", "character", "generic", "hellwalker_blue_fire_limb_s.decl"),
        os.path.join(args.out_dir, "decls", "particle", "character", "generic", "hellwalker_blue_fire_skin_flame.decl"),
        os.path.join(args.out_dir, "decls", "particle", "character", "generic", "hellwalker_blue_fire_skin_small.decl"),
        os.path.join(args.out_dir, "decls", "particle", "character", "generic", "hellwalker_blue_fire_shield_rim.decl"),
        os.path.join(args.out_dir, "decls", "particle", "character", "generic", "hellwalker_blue_arcs_s.decl"),
        os.path.join(args.out_dir, "decls", "menu", "main_menu.decl"),
        os.path.join(args.out_dir, "decls", "uiwidget", "ui", "screens", "mainmenu_extras", "mainmenu_extras.decl"),
        os.path.join(args.out_dir, "decls", "uiwidget", "screens", "mainmenu_campaign_saveslots", "mainmenu_campaign_saveslots.decl"),
        os.path.join(args.out_dir, "decls", "menuelement", "main_menu", "campaign_difficulty_presets_shape.decl"),
        os.path.join(args.out_dir, "darkagesmod.txt"),
        os.path.join(skip_intro_dir, "decls", "uiwidget", "ui", "screens", "menu_bethesda_logo.decl"),
        os.path.join(skip_intro_dir, "decls", "uiwidget", "ui", "screens", "menu_id_logo.decl"),
        os.path.join(skip_intro_dir, "darkagesmod.txt"),
    ]
    if (not args.force) and os.path.isfile(stamp_path) and all(os.path.isfile(p) for p in required_files):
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
    juicio_base_u8 = None
    juicio_eyes_u8 = None
    source_mode = "procedural_fallback"
    oo2 = load_oodle(args.tools_dir, args.game_dir)
    sdb_index = StreamDbIndex(base_dir)

    try:
        bims = read_vanilla_bims(common_res, {VANILLA_BASE_ASSET, VANILLA_EYES_ASSET}, oo2)

        if VANILLA_BASE_ASSET in bims:
            raw_base = extract_bim_rgba(sdb_index, bims[VANILLA_BASE_ASSET], oo2, 2048, 4096)
            if raw_base is not None:
                purga_base_u8 = recolor_base_skull_to_electric_blue(raw_base)
                juicio_base_u8 = recolor_base_skull_juicio_final(raw_base)

        if VANILLA_EYES_ASSET in bims:
            raw_eyes = extract_bim_rgba(sdb_index, bims[VANILLA_EYES_ASSET], oo2, 1024, 4096)
            if raw_eyes is not None:
                purga_eyes_u8 = recolor_eyes_overlay_to_electric_blue(raw_eyes)
                juicio_eyes_u8 = recolor_eyes_overlay_juicio_final(raw_eyes)

        if purga_base_u8 is not None and purga_eyes_u8 is not None:
            source_mode = "bc7_dual_layer_purga+juicio_final"
        elif purga_eyes_u8 is not None:
            source_mode = "bc7_eyes_only"
    except Exception as exc:
        print(f"[purga-art] Nota: fallback procedural para calavera ({exc})")

    if purga_eyes_u8 is None:
        purga_eyes_u8 = generate_procedural_eyes_fallback()
    if juicio_eyes_u8 is None:
        juicio_eyes_u8 = recolor_eyes_overlay_juicio_final(purga_eyes_u8)

    try:
        ui_written, skip_written = generate_patched_ui_decls(
            base_dir, common_archives, args.out_dir, skip_intro_dir, oo2
        )
    except Exception as exc:
        print(f"[purga-art] ERROR parcheando UI decls locales: {exc}", file=sys.stderr)
        return 3
    expected_stamp["uiDeclCount"] = ui_written
    expected_stamp["skipIntroDeclCount"] = skip_written

    blue_fire_written = 0
    try:
        blue_fire_written = generate_blue_fire_decls(base_dir, common_archives, args.out_dir, oo2)
    except Exception as exc:
        print(f"[purga-art] Nota: blue fire decls fallaron ({exc})")
    expected_stamp["blueFireDeclCount"] = blue_fire_written

    skin_aliases: list[str] = []
    skin_pngs = 0
    skin_decls = 0
    try:
        skin_aliases, skin_pngs, skin_decls = generate_armor_textures_and_decls(sdb_index, base_dir, args.out_dir, oo2)
    except Exception as exc:
        print(f"[purga-art] ERROR generando skins locales: {exc}", file=sys.stderr)
        return 2
    expected_stamp["skinPngCount"] = skin_pngs
    expected_stamp["skinMatDeclCount"] = skin_decls

    write_mod_package(
        args.out_dir,
        purga_base_u8,
        purga_eyes_u8,
        juicio_base_u8,
        juicio_eyes_u8,
        skin_aliases,
        source_mode,
        expected_stamp,
    )
    print(
        f"[purga-art] Generado ({source_mode}, ui_decls={ui_written}, skip_intro_decls={skip_written}, "
        f"blue_fire_decls={blue_fire_written}, skin_pngs={skin_pngs}, skin_mat_decls={skin_decls}): {args.out_dir}"
    )
    return 0


if __name__ == "__main__":
    sys.exit(main())
