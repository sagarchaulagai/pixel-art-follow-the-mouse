#!/usr/bin/env python3
"""
DesktopCompanion Asset Validation & Optimization Pipeline.

Reads the original sprite sheets and JSON manifests (never modifying them),
validates dimensions/coordinates/transparency, normalizes character scale and
ground-line anchors across all sheets, trims transparent borders while
preserving frame alignment, shelf-packs per-sheet compact PNG atlases, emits
unified animations.json metadata, generates resources/app.ico, and reports
exact original vs optimized disk and decoded memory metrics.
"""

from __future__ import annotations

import argparse
import json
import math
import os
import sys
from dataclasses import dataclass
from pathlib import Path
from typing import Any

from PIL import Image

CANONICAL_SIZE = 128
CANONICAL_STANDING_HEIGHT = 112.0  # Standing character pixel height inside 128x128
CANONICAL_GROUND_Y = 122.0         # Ground baseline Y inside 128x128
CANONICAL_CENTER_X = 64.0          # Horizontal center X inside 128x128
ATLAS_PADDING = 1                  # 1px transparent padding between tiles


@dataclass(frozen=True)
class SheetSpec:
    sheet_id: str
    png_name: str
    json_name: str
    atlas_name: str
    ref_animation: str
    ref_frame: int
    default_fps: float
    default_loop: bool


SHEETS: list[SheetSpec] = [
    SheetSpec("character", "character_sprite.png", "character_sprite.json", "character_atlas.png",
              "walk_north", 0, 6.0, True),
    SheetSpec("dancing", "dancing_sprite.png", "dancing_sprite.json", "dancing_atlas.png",
              "dance_loop", 0, 10.0, True),
    SheetSpec("drinking_boba", "drinking_boba_sprite.png", "drinking_boba_sprite.json", "drinking_boba_atlas.png",
              "drink_boba", 0, 8.0, True),
    SheetSpec("eating_martabak", "eating_martabak.png", "eating_martabak.json", "eating_martabak_atlas.png",
              "eat_martabak", 0, 8.0, True),
    SheetSpec("neon_sprint", "neon_style_sprite.png", "neon_style_sprite.json", "neon_sprint_atlas.png",
              "sprint_south", 0, 14.0, True),
    SheetSpec("pouting", "pouting_sprite.png", "pouting_sprite.json", "pouting_atlas.png",
              "pouting", 0, 8.0, True),
]

# Per-animation sensible playback defaults when JSON omits recommended_fps/loop
ANIM_DEFAULTS: dict[str, tuple[float, bool]] = {
    "idle_sitting": (2.0, True),
    "alert_surprised": (4.0, False),
    "tired_yawn": (2.0, False),
    "sleeping": (1.8, True),
    "scratch_self": (5.5, True),
    "scratch_north_wall": (5.5, True),
    "scratch_south_wall": (5.5, True),
    "scratch_east_wall": (5.5, True),
    "scratch_west_wall": (5.5, True),
    "walk_north": (7.0, True),
    "walk_northeast": (7.0, True),
    "walk_east": (7.0, True),
    "walk_southeast": (7.0, True),
    "walk_south": (7.0, True),
    "walk_southwest": (7.0, True),
    "walk_west": (7.0, True),
    "walk_northwest": (7.0, True),
}


def clean_alpha_and_rgb(img: Image.Image, alpha_cutoff: int = 4) -> Image.Image:
    """Zero faint background alpha noise and clear RGB under fully transparent pixels."""
    rgba = img.convert("RGBA")
    r, g, b, a = rgba.split()
    a_clean = a.point(lambda p: 0 if p <= alpha_cutoff else p)
    mask = a_clean.point(lambda p: 255 if p > 0 else 0)
    zero = Image.new("L", rgba.size, 0)
    r_clean = Image.composite(r, zero, mask)
    g_clean = Image.composite(g, zero, mask)
    b_clean = Image.composite(b, zero, mask)
    return Image.merge("RGBA", (r_clean, g_clean, b_clean, a_clean))


def resize_premultiplied_rgba(img: Image.Image, target_w: int, target_h: int) -> Image.Image:
    """Premultiplied-alpha LANCZOS resize to prevent dark/grey border halos."""
    rgba = clean_alpha_and_rgb(img, alpha_cutoff=4)
    if rgba.size == (target_w, target_h):
        return rgba

    # Convert to premultiplied RGBA (RGBa) before resizing, then convert back
    premul = rgba.convert("RGBa")
    resized_premul = premul.resize((target_w, target_h), Image.Resampling.LANCZOS)
    out = resized_premul.convert("RGBA")
    return clean_alpha_and_rgb(out, alpha_cutoff=3)


def measure_content_bbox(img: Image.Image, alpha_threshold: int = 16) -> tuple[int, int, int, int] | None:
    a = img.getchannel("A")
    mask = a.point(lambda p: 255 if p > alpha_threshold else 0)
    return mask.getbbox()


def shelf_pack(tiles: list[tuple[int, Image.Image]], padding: int = 1) -> tuple[Image.Image, dict[int, tuple[int, int, int, int]]]:
    """Shelf-pack trimmed tiles into a compact RGBA atlas with power-friendly width."""
    if not tiles:
        return Image.new("RGBA", (4, 4), (0, 0, 0, 0)), {}

    # Sort by height descending, then width descending for tight packing
    indexed = sorted(tiles, key=lambda item: (-item[1].height, -item[1].width, item[0]))
    total_area = sum((im.width + padding) * (im.height + padding) for _, im in indexed)
    max_tile_w = max(im.width + padding for _, im in indexed)

    # Try several candidate atlas widths around sqrt(area) to minimize total pixel area
    base_w = max(max_tile_w + padding, int(math.sqrt(total_area * 1.15)))
    candidates = sorted({
        max(max_tile_w + padding, ((w + 7) // 8) * 8)
        for w in [
            int(base_w * 0.75),
            int(base_w * 0.9),
            base_w,
            int(base_w * 1.15),
            int(base_w * 1.35),
            int(base_w * 1.6),
            256, 384, 512, 640, 768, 1024,
        ]
    })

    best_layout = None
    best_area = 10**18
    best_dims = (0, 0)

    for max_w in candidates:
        x = padding
        y = padding
        row_h = 0
        used_w = 0
        placements: dict[int, tuple[int, int, int, int]] = {}
        for idx, im in indexed:
            tw, th = im.size
            if x + tw + padding > max_w and x > padding:
                x = padding
                y += row_h + padding
                row_h = 0
            placements[idx] = (x, y, tw, th)
            x += tw + padding
            row_h = max(row_h, th)
            used_w = max(used_w, x)
        used_h = y + row_h + padding
        # Round to multiples of 4 for tidy alignment
        atlas_w = ((used_w + 3) // 4) * 4
        atlas_h = ((used_h + 3) // 4) * 4
        area = atlas_w * atlas_h
        if area < best_area:
            best_area = area
            best_dims = (atlas_w, atlas_h)
            best_layout = placements

    assert best_layout is not None
    atlas = Image.new("RGBA", best_dims, (0, 0, 0, 0))
    tile_map = dict(tiles)
    for idx, (px, py, tw, th) in best_layout.items():
        atlas.paste(tile_map[idx], (px, py))
    return atlas, best_layout


def build_app_icon(source_cell: Image.Image, ico_path: Path) -> None:
    """Create a crisp multi-resolution Windows .ico from the character idle sprite."""
    # Crop tightly with square aspect and small padding so the icon fills the tray nicely
    clean = clean_alpha_and_rgb(source_cell, alpha_cutoff=8)
    bb = measure_content_bbox(clean, alpha_threshold=24)
    if bb is None:
        cropped = clean
    else:
        bx0, by0, bx1, by1 = bb
        bw, bh = bx1 - bx0, by1 - by0
        side = int(max(bw, bh) * 1.08)
        cx = (bx0 + bx1) / 2.0
        cy = (by0 + by1) / 2.0
        sq = Image.new("RGBA", (side, side), (0, 0, 0, 0))
        paste_x = round(side / 2.0 - (cx - bx0))
        paste_y = round(side / 2.0 - (cy - by0))
        sq.paste(clean.crop(bb), (paste_x, paste_y))
        cropped = sq

    base_256 = resize_premultiplied_rgba(cropped, 256, 256)
    ico_path.parent.mkdir(parents=True, exist_ok=True)
    sizes = [(16, 16), (24, 24), (32, 32), (48, 48), (64, 64), (256, 256)]
    base_256.save(ico_path, format="ICO", sizes=sizes)


def validate_and_optimize(root_dir: Path, out_dir: Path, ico_path: Path, preview_path: Path | None, validate_only: bool) -> int:
    warnings: list[str] = []
    errors: list[str] = []

    report_sheets: list[dict[str, Any]] = []
    unified_atlases: dict[str, Any] = {}
    unified_animations: dict[str, Any] = {}

    total_orig_disk = 0
    total_orig_decoded = 0
    total_opt_disk = 0
    total_opt_decoded = 0

    idle_icon_source: Image.Image | None = None
    preview_frames: list[tuple[str, Image.Image]] = []

    if not validate_only:
        out_dir.mkdir(parents=True, exist_ok=True)

    for spec in SHEETS:
        png_path = root_dir / spec.png_name
        json_path = root_dir / spec.json_name

        if not png_path.exists():
            errors.append(f"Missing PNG: {png_path}")
            continue
        if not json_path.exists():
            errors.append(f"Missing JSON: {json_path}")
            continue

        try:
            with json_path.open("r", encoding="utf-8") as f:
                manifest = json.load(f)
        except Exception as exc:
            errors.append(f"Invalid JSON in {spec.json_name}: {exc}")
            continue

        try:
            im = Image.open(png_path)
            im.load()
        except Exception as exc:
            errors.append(f"Corrupted PNG {spec.png_name}: {exc}")
            continue

        meta = manifest.get("meta", {})
        anims = manifest.get("animations", {})
        w, h = im.size
        sw = int(meta.get("sheet_width", w))
        sh = int(meta.get("sheet_height", h))
        cols = int(meta.get("columns", 1))
        rows = int(meta.get("rows", 1))

        if sw <= 0 or sh <= 0:
            errors.append(f"{spec.json_name}: invalid meta sheet dimensions {sw}x{sh}")
            continue

        sx = w / sw
        sy = h / sh
        if abs(sx - 1.0) > 1e-4 or abs(sy - 1.0) > 1e-4:
            warnings.append(
                f"{spec.png_name}: actual size {w}x{h} differs from JSON meta {sw}x{sh} "
                f"(scale x={sx:.4f}, y={sy:.4f}, cell={w/cols:.1f}x{h/rows:.1f})"
            )
        if abs(sx - sy) > 1e-3:
            warnings.append(
                f"{spec.png_name}: non-square pixel aspect between JSON ({sw}x{sh}) and PNG ({w}x{h}); "
                f"preserving true PNG aspect ratio."
            )

        if im.mode != "RGBA":
            warnings.append(f"{spec.png_name}: mode is {im.mode}, converting to RGBA")
        rgba = im.convert("RGBA")

        orig_disk = png_path.stat().st_size
        orig_decoded = w * h * 4
        total_orig_disk += orig_disk
        total_orig_decoded += orig_decoded

        # Validate all animation frame rects
        sheet_frame_entries: list[tuple[str, dict[str, Any], tuple[int, int, int, int]]] = []
        for anim_name, anim_data in anims.items():
            frames = anim_data.get("frames", [])
            declared_count = anim_data.get("frameCount", len(frames))
            if declared_count != len(frames):
                warnings.append(
                    f"{spec.json_name}/{anim_name}: frameCount={declared_count} != len(frames)={len(frames)}"
                )
            for idx, fr in enumerate(frames):
                fx, fy, fw, fh = fr["x"], fr["y"], fr["w"], fr["h"]
                if fx < 0 or fy < 0 or fw <= 0 or fh <= 0 or fx + fw > sw or fy + fh > sh:
                    errors.append(
                        f"{spec.json_name}/{anim_name}[{idx}]: JSON rect ({fx},{fy},{fw},{fh}) outside {sw}x{sh}"
                    )
                    continue
                x0 = round(fx * sx)
                y0 = round(fy * sy)
                x1 = round((fx + fw) * sx)
                y1 = round((fy + fh) * sy)
                if x0 < 0 or y0 < 0 or x1 > w or y1 > h or x1 <= x0 or y1 <= y0:
                    errors.append(
                        f"{spec.png_name}/{anim_name}[{idx}]: mapped rect ({x0},{y0})-({x1},{y1}) outside {w}x{h}"
                    )
                    continue
                sheet_frame_entries.append((anim_name, fr, (x0, y0, x1, y1)))

        if validate_only:
            print(f"[OK] Validated {spec.png_name} ({w}x{h}, {len(sheet_frame_entries)} frames)")
            continue

        # Measure reference standing height & ground line for consistent cross-sheet scale and anchor
        ref_frames = anims[spec.ref_animation]["frames"]
        ref_fr = ref_frames[spec.ref_frame]
        rx0 = round(ref_fr["x"] * sx)
        ry0 = round(ref_fr["y"] * sy)
        rx1 = round((ref_fr["x"] + ref_fr["w"]) * sx)
        ry1 = round((ref_fr["y"] + ref_fr["h"]) * sy)
        ref_cell = rgba.crop((rx0, ry0, rx1, ry1))
        ref_bb = measure_content_bbox(ref_cell, alpha_threshold=16)
        assert ref_bb is not None, f"Empty reference frame {spec.sheet_id}/{spec.ref_animation}"
        ref_height = float(ref_bb[3] - ref_bb[1])
        ref_ground_y = float(ref_bb[3])
        ref_cell_cx = (rx1 - rx0) / 2.0

        # Uniform scale so standing character height == CANONICAL_STANDING_HEIGHT across all sheets
        scale = CANONICAL_STANDING_HEIGHT / ref_height

        # Capture idle_sitting high-res cell for icon generation
        if spec.sheet_id == "character" and "idle_sitting" in anims:
            ifr = anims["idle_sitting"]["frames"][0]
            idle_icon_source = rgba.crop((
                round(ifr["x"] * sx), round(ifr["y"] * sy),
                round((ifr["x"] + ifr["w"]) * sx), round((ifr["y"] + ifr["h"]) * sy),
            ))

        # Normalize each frame onto CANONICAL_SIZE x CANONICAL_SIZE, then tightly trim
        trimmed_tiles: list[tuple[int, Image.Image]] = []
        frame_meta_list: list[dict[str, Any]] = []

        for tile_idx, (anim_name, fr, rect) in enumerate(sheet_frame_entries):
            x0, y0, x1, y1 = rect
            cell = rgba.crop(rect)
            cell_w = x1 - x0
            cell_h = y1 - y0
            new_w = max(1, round(cell_w * scale))
            new_h = max(1, round(cell_h * scale))
            scaled = resize_premultiplied_rgba(cell, new_w, new_h)

            # Anchor cell center X -> CANONICAL_CENTER_X, sheet ground Y -> CANONICAL_GROUND_Y
            paste_x = round(CANONICAL_CENTER_X - ref_cell_cx * scale)
            paste_y = round(CANONICAL_GROUND_Y - ref_ground_y * scale)

            canvas = Image.new("RGBA", (CANONICAL_SIZE, CANONICAL_SIZE), (0, 0, 0, 0))
            canvas.paste(scaled, (paste_x, paste_y))

            # Collect a couple frames for visual verification sheet
            if (anim_name in ("idle_sitting", "walk_south", "sleeping", "alert_surprised", "tired_yawn") and fr["frame"] == 0) or \
               (anim_name == "dance_loop" and fr["frame"] in (0, 10)) or \
               (anim_name in ("drink_boba", "eat_martabak", "pouting") and fr["frame"] in (0, 6)) or \
               (anim_name in ("sprint_south", "sprint_east") and fr["frame"] in (0, 5, 7)):
                preview_frames.append((f"{anim_name}[{fr['frame']}]", canvas.copy()))

            bb = measure_content_bbox(canvas, alpha_threshold=1)
            if bb is None:
                bb = (CANONICAL_SIZE // 2, CANONICAL_SIZE // 2, CANONICAL_SIZE // 2 + 1, CANONICAL_SIZE // 2 + 1)
            bx0, by0, bx1, by1 = bb
            trimmed = canvas.crop((bx0, by0, bx1, by1))
            trimmed_tiles.append((tile_idx, trimmed))
            frame_meta_list.append({
                "anim_name": anim_name,
                "frame_index": fr.get("frame", 0),
                "offsetX": bx0,
                "offsetY": by0,
                "w": bx1 - bx0,
                "h": by1 - by0,
                "phase": fr.get("phase", ""),
                "durationMs": fr.get("durationMs", 0),
            })

        atlas_img, placements = shelf_pack(trimmed_tiles, padding=ATLAS_PADDING)
        atlas_path = out_dir / spec.atlas_name
        atlas_img.save(atlas_path, format="PNG", optimize=True, compress_level=9)

        opt_disk = atlas_path.stat().st_size
        opt_decoded = atlas_img.width * atlas_img.height * 4
        total_opt_disk += opt_disk
        total_opt_decoded += opt_decoded

        unified_atlases[spec.sheet_id] = {
            "file": spec.atlas_name,
            "width": atlas_img.width,
            "height": atlas_img.height,
            "fileBytes": opt_disk,
            "decodedBytes": opt_decoded,
        }

        # Group frames back by animation name
        grouped: dict[str, list[dict[str, Any]]] = {}
        for tile_idx, fm in enumerate(frame_meta_list):
            px, py, tw, th = placements[tile_idx]
            entry: dict[str, Any] = {
                "x": px,
                "y": py,
                "w": tw,
                "h": th,
                "offsetX": fm["offsetX"],
                "offsetY": fm["offsetY"],
            }
            if fm["phase"]:
                entry["phase"] = fm["phase"]
            if fm["durationMs"] > 0:
                entry["durationMs"] = fm["durationMs"]
            grouped.setdefault(fm["anim_name"], []).append(entry)

        meta_fps = meta.get("recommended_fps")
        meta_loop = meta.get("loop")

        for anim_name, anim_data in anims.items():
            default_fps, default_loop = ANIM_DEFAULTS.get(
                anim_name,
                (float(meta_fps) if meta_fps else spec.default_fps,
                 bool(meta_loop) if meta_loop is not None else spec.default_loop),
            )
            anim_entry: dict[str, Any] = {
                "atlas": spec.sheet_id,
                "fps": default_fps,
                "loop": default_loop,
                "frameCount": len(grouped.get(anim_name, [])),
                "frames": grouped.get(anim_name, []),
            }
            if "direction" in anim_data:
                anim_entry["direction"] = anim_data["direction"]
            unified_animations[anim_name] = anim_entry

        report_sheets.append({
            "sheet": spec.sheet_id,
            "originalFile": spec.png_name,
            "originalDims": f"{w}x{h}",
            "jsonMetaDims": f"{sw}x{sh}",
            "originalDiskBytes": orig_disk,
            "originalDecodedBytes": orig_decoded,
            "optimizedFile": spec.atlas_name,
            "optimizedDims": f"{atlas_img.width}x{atlas_img.height}",
            "optimizedDiskBytes": opt_disk,
            "optimizedDecodedBytes": opt_decoded,
            "frameCount": len(sheet_frame_entries),
            "diskReductionPct": round((1.0 - opt_disk / orig_disk) * 100.0, 2),
            "memoryReductionPct": round((1.0 - opt_decoded / orig_decoded) * 100.0, 2),
            "scaleFactor": round(scale, 5),
            "refStandingHeightPx": round(ref_height, 1),
        })

    if errors:
        print("ERRORS:", file=sys.stderr)
        for e in errors:
            print(f"  - {e}", file=sys.stderr)
        return 1

    if warnings:
        print("VALIDATION NOTES / INCONSISTENCIES DETECTED:")
        for w_msg in warnings:
            print(f"  * {w_msg}")

    if validate_only:
        print(f"Validation succeeded across {len(SHEETS)} sprite sheets.")
        return 0

    # Write unified animations.json
    unified_manifest = {
        "formatVersion": 1,
        "canonicalSize": CANONICAL_SIZE,
        "anchorX": int(CANONICAL_CENTER_X),
        "anchorY": int(CANONICAL_GROUND_Y),
        "atlases": unified_atlases,
        "animations": unified_animations,
    }
    manifest_out = out_dir / "animations.json"
    with manifest_out.open("w", encoding="utf-8") as f:
        json.dump(unified_manifest, f, separators=(",", ":"))

    # Generate app.ico
    if idle_icon_source is not None:
        build_app_icon(idle_icon_source, ico_path)
        print(f"Generated icon: {ico_path} ({ico_path.stat().st_size:,} bytes)")

    # Save optimization report
    report = {
        "canonicalSize": CANONICAL_SIZE,
        "canonicalStandingHeight": CANONICAL_STANDING_HEIGHT,
        "anchor": [CANONICAL_CENTER_X, CANONICAL_GROUND_Y],
        "manifestBytes": manifest_out.stat().st_size,
        "totalOriginalDiskBytes": total_orig_disk,
        "totalOriginalDecodedBytes": total_orig_decoded,
        "totalOptimizedDiskBytes": total_opt_disk,
        "totalOptimizedDecodedBytes": total_opt_decoded,
        "totalDiskReductionPct": round((1.0 - total_opt_disk / total_orig_disk) * 100.0, 2),
        "totalDecodedReductionPct": round((1.0 - total_opt_decoded / total_orig_decoded) * 100.0, 2),
        "warnings": warnings,
        "sheets": report_sheets,
    }
    report_path = out_dir / "optimization_report.json"
    with report_path.open("w", encoding="utf-8") as f:
        json.dump(report, f, indent=2)

    # Print summary table
    print("\n=== ASSET OPTIMIZATION SUMMARY ===")
    print(f"{'Sheet':<16} {'Orig Dims':<11} {'Opt Atlas':<10} {'Orig Disk':>10} {'Opt Disk':>10} {'Orig RAM':>9} {'Opt RAM':>9}")
    for s in report_sheets:
        print(
            f"{s['sheet']:<16} {s['originalDims']:<11} {s['optimizedDims']:<10} "
            f"{s['originalDiskBytes']/1024/1024:>8.2f}MB {s['optimizedDiskBytes']/1024:>8.1f}KB "
            f"{s['originalDecodedBytes']/1024/1024:>7.2f}MB {s['optimizedDecodedBytes']/1024/1024:>7.2f}MB"
        )
    print("-" * 82)
    print(
        f"{'TOTAL':<16} {'':<11} {'':<10} "
        f"{total_orig_disk/1024/1024:>8.2f}MB {total_opt_disk/1024:>8.1f}KB "
        f"{total_orig_decoded/1024/1024:>7.2f}MB {total_opt_decoded/1024/1024:>7.2f}MB"
    )
    print(
        f"Disk reduction: {report['totalDiskReductionPct']:.2f}% | "
        f"Decoded RGBA reduction (all atlases): {report['totalDecodedReductionPct']:.2f}% | "
        f"Unified manifest: {manifest_out.stat().st_size:,} bytes"
    )

    # Optional visual alignment check preview
    if preview_path is not None and preview_frames:
        from PIL import ImageDraw
        cols_p = 7
        rows_p = math.ceil(len(preview_frames) / cols_p)
        cell_p = 148
        sheet = Image.new("RGBA", (cols_p * cell_p, rows_p * cell_p), (34, 38, 46, 255))
        draw = ImageDraw.Draw(sheet)
        for idx, (label, frame_img) in enumerate(preview_frames):
            gx = (idx % cols_p) * cell_p + 10
            gy = (idx // cols_p) * cell_p + 18
            # Draw 128x128 box + ground line (green) + center X (blue) + top standing line (yellow)
            draw.rectangle([gx, gy, gx + 127, gy + 127], outline=(80, 85, 100, 255))
            draw.line([gx, gy + int(CANONICAL_GROUND_Y), gx + 127, gy + int(CANONICAL_GROUND_Y)], fill=(60, 220, 120, 180))
            draw.line([gx, gy + int(CANONICAL_GROUND_Y - CANONICAL_STANDING_HEIGHT), gx + 127, gy + int(CANONICAL_GROUND_Y - CANONICAL_STANDING_HEIGHT)], fill=(220, 200, 60, 120))
            draw.line([gx + int(CANONICAL_CENTER_X), gy, gx + int(CANONICAL_CENTER_X), gy + 127], fill=(80, 140, 240, 120))
            sheet.alpha_composite(frame_img, (gx, gy))
            draw.text((gx, gy - 14), label, fill=(240, 240, 245, 255))
        preview_path.parent.mkdir(parents=True, exist_ok=True)
        sheet.save(preview_path)
        print(f"Saved visual alignment preview: {preview_path}")

    return 0


def main() -> int:
    parser = argparse.ArgumentParser(description="Validate and optimize DesktopCompanion sprite assets.")
    parser.add_argument("--root", type=Path, default=Path(__file__).resolve().parent.parent,
                        help="Project root containing original PNG and JSON files")
    parser.add_argument("--out", type=Path, default=None,
                        help="Output directory for optimized assets (default: <root>/assets_optimized)")
    parser.add_argument("--ico", type=Path, default=None,
                        help="Output path for generated app.ico (default: <root>/resources/app.ico)")
    parser.add_argument("--preview", type=Path, default=None,
                        help="Optional output path for alignment verification image")
    parser.add_argument("--validate-only", action="store_true",
                        help="Only validate original assets without writing optimized outputs")
    args = parser.parse_args()

    root = args.root.resolve()
    out_dir = (args.out or (root / "assets_optimized")).resolve()
    ico_path = (args.ico or (root / "resources" / "app.ico")).resolve()
    return validate_and_optimize(root, out_dir, ico_path, args.preview, args.validate_only)


if __name__ == "__main__":
    sys.exit(main())
