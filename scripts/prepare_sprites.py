"""Build aligned 512x640 (4 cols x 5 rows) RGBA samurai_sheet.png + app.ico
with a single uniform character scale across ALL 20 frames.
"""

from collections import deque
from pathlib import Path
from PIL import Image

import sys

# Usage: python prepare_sprites.py <samurai_sheet_raw.jpg> <samurai_walk_strip.jpg>
SRC_MAIN = Path(sys.argv[1]) if len(sys.argv) > 1 else Path("samurai_sheet_raw.jpg")
SRC_WALK = Path(sys.argv[2]) if len(sys.argv) > 2 else Path("samurai_walk_strip.jpg")
ASSETS_DIR = Path(__file__).resolve().parent.parent / "assets"
OUT_PNG = ASSETS_DIR / "samurai_sheet.png"
OUT_ICO = ASSETS_DIR / "app.ico"

CELL_OUT = 128
GRID_COLS = 4
GRID_ROWS = 5
BOTTOM_PAD = 4


def is_bg_pixel(r: int, g: int, b: int) -> bool:
    return r >= 238 and g >= 238 and b >= 238 and max(r, g, b) - min(r, g, b) <= 18


def flood_remove_bg(img: Image.Image) -> Image.Image:
    rgba = img.convert("RGBA")
    w, h = rgba.size
    px = rgba.load()

    visited = bytearray(w * h)
    q: deque[tuple[int, int]] = deque()

    def try_push(x: int, y: int) -> None:
        idx = y * w + x
        if visited[idx]:
            return
        r, g, b, _ = px[x, y]
        if is_bg_pixel(r, g, b):
            visited[idx] = 1
            q.append((x, y))

    for x in range(w):
        try_push(x, 0)
        try_push(x, h - 1)
    for y in range(h):
        try_push(0, y)
        try_push(w - 1, y)

    while q:
        x, y = q.popleft()
        px[x, y] = (0, 0, 0, 0)
        if x > 0:
            try_push(x - 1, y)
        if x + 1 < w:
            try_push(x + 1, y)
        if y > 0:
            try_push(x, y - 1)
        if y + 1 < h:
            try_push(x, y + 1)

    for y in range(1, h - 1):
        for x in range(1, w - 1):
            r, g, b, a = px[x, y]
            if a == 0:
                continue
            lum = (r + g + b) / 3.0
            if lum > 205 and max(r, g, b) - min(r, g, b) < 25:
                neighbors_clear = (
                    px[x - 1, y][3] == 0
                    or px[x + 1, y][3] == 0
                    or px[x, y - 1][3] == 0
                    or px[x, y + 1][3] == 0
                )
                if neighbors_clear:
                    alpha = max(0, min(255, int((255 - lum) * 3.2)))
                    px[x, y] = (r, g, b, alpha)

    return rgba


def extract_grid_cells(rgba: Image.Image, rows: int, cols: int) -> list[list[Image.Image]]:
    w, h = rgba.size
    px = rgba.load()
    comp_id = [-1] * (w * h)
    components: list[tuple[list[int], float, float, int]] = []

    dirs = [(-1, -1), (0, -1), (1, -1), (-1, 0), (1, 0), (-1, 1), (0, 1), (1, 1)]
    for y in range(h):
        for x in range(w):
            idx = y * w + x
            if comp_id[idx] != -1 or px[x, y][3] == 0:
                continue
            cid = len(components)
            q: deque[tuple[int, int]] = deque([(x, y)])
            comp_id[idx] = cid
            pixels: list[int] = []
            sx = 0
            sy = 0
            while q:
                cx, cy = q.popleft()
                pixels.append(cy * w + cx)
                sx += cx
                sy += cy
                for dx, dy in dirs:
                    nx, ny = cx + dx, cy + dy
                    if 0 <= nx < w and 0 <= ny < h:
                        nidx = ny * w + nx
                        if comp_id[nidx] == -1 and px[nx, ny][3] > 0:
                            comp_id[nidx] = cid
                            q.append((nx, ny))
            n = len(pixels)
            components.append((pixels, sx / n, sy / n, n))

    cw = w / cols
    ch = h / rows
    slot_centers = [[((c + 0.5) * cw, (r + 0.5) * ch) for c in range(cols)] for r in range(rows)]
    slot_best = [[(-1, 0) for _ in range(cols)] for _ in range(rows)]
    for cid, (_, mx, my, count) in enumerate(components):
        r = min(rows - 1, max(0, int(my / ch)))
        c = min(cols - 1, max(0, int(mx / cw)))
        if count > slot_best[r][c][1]:
            slot_best[r][c] = (cid, count)
            slot_centers[r][c] = (mx, my)

    cell_images = [[Image.new("RGBA", (w, h), (0, 0, 0, 0)) for _ in range(cols)] for _ in range(rows)]
    cell_px = [[cell_images[r][c].load() for c in range(cols)] for r in range(rows)]

    for cid, (pixels, mx, my, count) in enumerate(components):
        if count < 6:
            continue
        r = min(rows - 1, max(0, int(my / ch)))
        best_c = 0
        best_d2 = 1e18
        for c in range(cols):
            cx, cy = slot_centers[r][c]
            d2 = (mx - cx) ** 2 + (my - cy) ** 2
            if d2 < best_d2:
                best_d2 = d2
                best_c = c
        dst = cell_px[r][best_c]
        for p in pixels:
            py, px_x = divmod(p, w)
            dst[px_x, py] = px[px_x, py]

    out: list[list[Image.Image]] = []
    for r in range(rows):
        row_out = []
        for c in range(cols):
            bbox = cell_images[r][c].getbbox()
            row_out.append(cell_images[r][c].crop(bbox) if bbox else Image.new("RGBA", (1, 1), (0, 0, 0, 0)))
        out.append(row_out)
    return out


def helmet_width(im: Image.Image) -> int:
    w, h = im.size
    px = im.load()
    spans = []
    for y in range(int(h * 0.15), int(h * 0.48)):
        xs = [x for x in range(w) if px[x, y][3] > 128]
        if xs:
            spans.append(xs[-1] - xs[0])
    return max(spans) if spans else w


def place_uniform(sprite: Image.Image, target_size: int, scale: float) -> Image.Image:
    canvas = Image.new("RGBA", (target_size, target_size), (0, 0, 0, 0))
    sw, sh = sprite.size
    nw = max(1, int(round(sw * scale)))
    nh = max(1, int(round(sh * scale)))

    # Clamp only if extreme arc slightly exceeds cell width/height while keeping aspect ratio
    if nw > target_size - 2 or nh > target_size - BOTTOM_PAD:
        fit = min((target_size - 2) / nw, (target_size - BOTTOM_PAD) / nh)
        nw = max(1, int(round(nw * fit)))
        nh = max(1, int(round(nh * fit)))

    resized = sprite.resize((nw, nh), Image.Resampling.LANCZOS)
    ox = (target_size - nw) // 2
    oy = target_size - BOTTOM_PAD - nh
    canvas.paste(resized, (ox, oy), resized)
    return canvas


def main() -> None:
    OUT_PNG.parent.mkdir(parents=True, exist_ok=True)
    main_cleaned = flood_remove_bg(Image.open(SRC_MAIN).convert("RGB"))
    main_cells = extract_grid_cells(main_cleaned, 4, GRID_COLS)

    walk_cleaned = flood_remove_bg(Image.open(SRC_WALK).convert("RGB"))
    walk_cells = extract_grid_cells(walk_cleaned, 1, GRID_COLS)[0]

    # Compute ONE uniform scale for all 16 frames of SRC_MAIN so the samurai never shrinks/grows across animations
    max_main_w = max(main_cells[r][c].size[0] for r in range(4) for c in range(GRID_COLS))
    max_main_h = max(main_cells[r][c].size[1] for r in range(4) for c in range(GRID_COLS))
    scale_main = min((CELL_OUT - 4) / max_main_w, (CELL_OUT - BOTTOM_PAD * 2) / max_main_h)

    # Match walk scale by averaging helmet-width parity and total height parity against Idle Frame 0
    idle_w_helm = helmet_width(main_cells[0][0])
    idle_h = main_cells[0][0].size[1]
    walk_w_helm = sum(helmet_width(walk_cells[c]) for c in range(GRID_COLS)) / GRID_COLS
    walk_h = sum(walk_cells[c].size[1] for c in range(GRID_COLS)) / GRID_COLS

    scale_by_helm = scale_main * (idle_w_helm / walk_w_helm)
    scale_by_height = scale_main * (idle_h / walk_h)
    scale_walk = 0.5 * (scale_by_helm + scale_by_height)

    sheet = Image.new("RGBA", (CELL_OUT * GRID_COLS, CELL_OUT * GRID_ROWS), (0, 0, 0, 0))
    first_cell = None
    for r in range(4):
        for c in range(GRID_COLS):
            fitted = place_uniform(main_cells[r][c], CELL_OUT, scale_main)
            if r == 0 and c == 0:
                first_cell = fitted
            sheet.paste(fitted, (c * CELL_OUT, r * CELL_OUT), fitted)

    for c in range(GRID_COLS):
        fitted = place_uniform(walk_cells[c], CELL_OUT, scale_walk)
        sheet.paste(fitted, (c * CELL_OUT, 4 * CELL_OUT), fitted)

    sheet.save(OUT_PNG, "PNG", optimize=True)
    print(f"Saved {OUT_PNG} ({OUT_PNG.stat().st_size} bytes, {sheet.size}, s_main={scale_main:.4f}, s_walk={scale_walk:.4f})")

    if first_cell is not None:
        bbox = first_cell.getbbox()
        if bbox:
            x0, y0, x1, y1 = bbox
            head_h = int((y1 - y0) * 0.72)
            icon_crop = first_cell.crop((x0, y0, x1, y0 + head_h))
            side = max(icon_crop.size) + 8
            sq = Image.new("RGBA", (side, side), (0, 0, 0, 0))
            sq.paste(icon_crop, ((side - icon_crop.width) // 2, (side - icon_crop.height) // 2), icon_crop)
            sq.save(OUT_ICO, format="ICO", sizes=[(16, 16), (24, 24), (32, 32), (48, 48), (64, 64)])
            print(f"Saved {OUT_ICO} ({OUT_ICO.stat().st_size} bytes)")


if __name__ == "__main__":
    main()
