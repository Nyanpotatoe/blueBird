######################################################################################################
#-----------------------------------------------------------------------------------------------------#
#                               SDP Team 39 Image Classifier Module
#
#                               Filename        : dataclean2.py
#                               Creator         : Nick Sydorenko
#                               Date of Creation: 12/01/2025
#                               Version         : 4.1
#
#-----------------------------------------------------------------------------------------------------#
######################################################################################################

import os
import random
from pathlib import Path
from PIL import Image
import pandas as pd
from tqdm import tqdm
import shutil
import cv2  # <-- added for fast image size reading

# ------------- USER CONFIG -------------
ROOT = Path("../Raw Data")                     # top-level Raw Data folder, relative to Scripts/
BIRDSAI_ROOT = ROOT / "TrainReal"             # images/<seq>/ and annotations/<seq>.csv
SKIMOVIE_ROOT = ROOT / "Skimovie_dataset"    # images/ and videos/
OUTPUT_ROOT = Path("../Clean Data/merged_set")
VAL_SPLIT = 0.1
TEST_SPLIT = 0.05
RANDOM_SEED = 42
# ---------------------------------------

random.seed(RANDOM_SEED)


# --- Helpers -------------------------------------------------------------
def ensure_dirs():
    for split in ("train", "val", "test"):
        (OUTPUT_ROOT / "images" / split).mkdir(parents=True, exist_ok=True)
        (OUTPUT_ROOT / "labels" / split).mkdir(parents=True, exist_ok=True)


def is_grayscale_pil(img: Image.Image) -> bool:
    return img.mode == "L"


def to_rgb_pil(img: Image.Image) -> Image.Image:
    if is_grayscale_pil(img):
        return Image.merge("RGB", (img, img, img))
    if img.mode == "RGBA":
        return img.convert("RGB")
    return img.convert("RGB")


def find_image_for_frame(seq_dir: Path, frame_idx: int):
    exts = [".jpg", ".jpeg", ".png", ".tif", ".bmp"]
    tries = []
    for pad in (6, 5, 4, 3, 2, 1):
        tries.append(f"{frame_idx:0{pad}d}")
        tries.append(f"frame{frame_idx:0{pad}d}")
    tries.append(str(frame_idx))
    tries.append(f"frame{frame_idx}")
    for candidate in tries:
        for ext in exts:
            p = seq_dir / (candidate + ext)
            if p.exists():
                return p
    token = str(frame_idx)
    for p in seq_dir.iterdir():
        if p.is_file() and p.suffix.lower() in exts and token in p.stem:
            return p
    return None


def mot_to_yolo_line(x, y, w, h, W, H, class_id=0):
    x_c = (x + w / 2.0) / W
    y_c = (y + h / 2.0) / H
    w_n = w / W
    h_n = h / H
    eps = 1e-6
    x_c = min(max(x_c, eps), 1 - eps)
    y_c = min(max(y_c, eps), 1 - eps)
    w_n = min(max(w_n, eps), 1 - eps)
    h_n = min(max(h_n, eps), 1 - eps)
    return f"{class_id} {x_c:.6f} {y_c:.6f} {w_n:.6f} {h_n:.6f}"


# --- BIRDSAI -------------------------------------------------------------
def process_birdsai():
    print("Processing BIRDSAI...")
    images_root = BIRDSAI_ROOT / "images"
    ann_root = BIRDSAI_ROOT / "annotations"
    pairs = []

    if not images_root.exists() or not ann_root.exists():
        print("BIRDSAI folders not found; skipping.")
        return pairs

    seqs = sorted([d for d in images_root.iterdir() if d.is_dir()])
    for seq_dir in tqdm(seqs, desc="BIRDSAI seqs"):
        seq_name = seq_dir.name
        csv_path = ann_root / f"{seq_name}.csv"
        if not csv_path.exists():
            alt = ann_root / f"{seq_name}.txt"
            if alt.exists():
                csv_path = alt
            else:
                tqdm.write(f"[BIRDSAI] Missing CSV for {seq_name}, skipping.")
                continue

        try:
            df = pd.read_csv(csv_path, header=None)
        except Exception as e:
            tqdm.write(f"[BIRDSAI] Failed to read {csv_path}: {e}")
            continue

        while df.shape[1] < 10:
            df[df.shape[1]] = -1
        df = df.iloc[:, :10]
        df.columns = ["frame", "id", "x", "y", "w", "h", "class", "species", "occlusion", "noise"]

        grouped = df.groupby("frame")
        img_cache = {}  # <--- cache image sizes
        for frame_idx, group in grouped:
            img_path = find_image_for_frame(seq_dir, int(frame_idx))
            if img_path is None:
                continue

            # check cache
            if img_path in img_cache:
                W, H = img_cache[img_path]
            else:
                img_cv = cv2.imread(str(img_path))
                if img_cv is None:
                    continue
                H, W = img_cv.shape[:2]
                img_cache[img_path] = (W, H)  # save in cache

            yolo_lines = []
            for _, row in group.iterrows():
                x, y, w, h = float(row["x"]), float(row["y"]), float(row["w"]), float(row["h"])
                if w <= 0 or h <= 0:
                    continue
                yolo_lines.append(mot_to_yolo_line(x, y, w, h, W, H))
            if yolo_lines:
                pairs.append((img_path, yolo_lines, "birdsai"))
    return pairs



# --- SKIMOVIE ------------------------------------------------------------
def process_skimovie():
    print("Processing Skimovie...")
    pairs = []
    img_cache = {}  # cache image sizes to avoid reopening

    # --- Flat images/ with PNG + TXT ---
    flat_images_dir = SKIMOVIE_ROOT / "images"
    if flat_images_dir.exists():
        flat_images = [p for p in flat_images_dir.iterdir() if p.is_file() and p.suffix.lower() in [".png",".jpg",".jpeg"]]
        for img_path in tqdm(flat_images, desc="Skimovie flat images"):
            txt_path = img_path.with_suffix(".txt")
            if not txt_path.exists():
                continue
            try:
                df = pd.read_csv(txt_path, header=None)
            except Exception:
                continue

            if img_path in img_cache:
                W, H = img_cache[img_path]
            else:
                img_cv = cv2.imread(str(img_path))
                if img_cv is None:
                    continue
                H, W = img_cv.shape[:2]
                img_cache[img_path] = (W, H)

            yolo_lines = []
            for _, row in df.iterrows():
                if len(row) >= 6:
                    x, y, w, h = float(row[2]), float(row[3]), float(row[4]), float(row[5])
                elif len(row) == 4:
                    x, y, w, h = float(row[0]), float(row[1]), float(row[2]), float(row[3])
                else:
                    continue
                yolo_lines.append(mot_to_yolo_line(x, y, w, h, W, H))
            if yolo_lines:
                pairs.append((img_path, yolo_lines, "skimovie"))

    # --- videos/videoX/frames + gt/gt.txt ---
    videos_dir = SKIMOVIE_ROOT / "videos"
    if videos_dir.exists():
        for vdir in tqdm(sorted(videos_dir.iterdir()), desc="Skimovie videos"):
            frames_dir = vdir / "frames"
            gt_path = None
            gt_dir = vdir / "gt"

            # locate gt file
            if gt_dir.exists():
                for p in sorted(gt_dir.iterdir()):
                    if p.suffix.lower() in [".txt",".csv"]:
                        gt_path = p
                        break
            else:
                for candidate in ("gt.txt","gt.csv","gt"):
                    cand = vdir / candidate
                    if cand.exists():
                        gt_path = cand
                        break
            if frames_dir.exists() is False or gt_path is None:
                continue

            try:
                df = pd.read_csv(gt_path, header=None)
            except Exception:
                continue
            while df.shape[1] < 10:
                df[df.shape[1]] = -1
            df = df.iloc[:, :10]
            df.columns = ["frame","id","x","y","w","h","conf","X","Y","Z"]
            df = df[df["conf"] != 0]

            grouped = df.groupby("frame")
            for frame_idx, group in grouped:
                img_path = find_image_for_frame(frames_dir, int(frame_idx))
                if img_path is None:
                    continue

                if img_path in img_cache:
                    W, H = img_cache[img_path]
                else:
                    img_cv = cv2.imread(str(img_path))
                    if img_cv is None:
                        continue
                    H, W = img_cv.shape[:2]
                    img_cache[img_path] = (W, H)

                yolo_lines = []
                for _, row in group.iterrows():
                    x, y, w, h = float(row["x"]), float(row["y"]), float(row["w"]), float(row["h"])
                    if w <= 0 or h <= 0:
                        continue
                    yolo_lines.append(mot_to_yolo_line(x, y, w, h, W, H))
                if yolo_lines:
                    pairs.append((img_path, yolo_lines, "skimovie"))

    return pairs


# --- Merge, shuffle, save ------------------------------------------------
def save_pairs(all_pairs):
    ensure_dirs()
    random.shuffle(all_pairs)
    n = len(all_pairs)
    n_test = int(n * TEST_SPLIT)
    n_val = int(n * VAL_SPLIT)
    n_train = n - n_val - n_test

    train_pairs = all_pairs[:n_train]
    val_pairs = all_pairs[n_train:n_train+n_val]
    test_pairs = all_pairs[n_train+n_val:]

    def write_list(pairs, split):
        img_out = OUTPUT_ROOT / "images" / split
        lbl_out = OUTPUT_ROOT / "labels" / split
        for img_path, yolo_lines, source in tqdm(pairs, desc=f"Writing {split}"):
            stem = img_path.stem
            out_name = f"{source}_{stem}{img_path.suffix}"
            out_img_path = img_out / out_name
            try:
                with Image.open(img_path) as im:
                    im_rgb = to_rgb_pil(im)
                    im_rgb.save(out_img_path)
            except Exception as e:
                tqdm.write(f"Failed to copy {img_path}: {e}")
                continue
            lbl_name = out_name.rsplit(".",1)[0]+".txt"
            with open(lbl_out / lbl_name, "w") as f:
                f.write("\n".join(yolo_lines))

    write_list(train_pairs, "train")
    write_list(val_pairs, "val")
    write_list(test_pairs, "test")

    print(f"\nSaved:")
    print(f"  train: {len(train_pairs)} images")
    print(f"  val:   {len(val_pairs)} images")
    print(f"  test:  {len(test_pairs)} images")
    print(f"YOLO dataset root: {OUTPUT_ROOT}")


def write_data_yaml():
    yaml_path = OUTPUT_ROOT / "data.yaml"
    content = f"""train: {str((OUTPUT_ROOT/'images'/'train').resolve())}
val:   {str((OUTPUT_ROOT/'images'/'val').resolve())}
test:  {str((OUTPUT_ROOT/'images'/'test').resolve())}

nc: 1
names: ['organism']
"""
    yaml_path.write_text(content)
    print(f"Wrote data.yaml -> {yaml_path}")


# --- main ---------------------------------------------------------------
def main():
    all_pairs = []
    all_pairs += process_birdsai()
    all_pairs += process_skimovie()
    if len(all_pairs) == 0:
        print("No labeled images found. Exiting.")
        return
    save_pairs(all_pairs)
    write_data_yaml()


if __name__ == "__main__":
    main()
