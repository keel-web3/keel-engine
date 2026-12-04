"""Compare matched binary object masks in screen space. White is the visible object."""
import argparse
import json
from pathlib import Path

from PIL import Image, ImageChops


def read_mask(path):
    with Image.open(path) as image:
        mask = image.convert("L")
    colors = {i for i, pixels in enumerate(mask.histogram()) if pixels}
    if not colors.issubset({0,255}):
        raise ValueError(f"Expected a binary object mask at {path}")
    return mask


def count(mask):
    return mask.histogram()[255]


def compare(reference, candidate):
    if reference.size != candidate.size:
        raise ValueError("Match camera, framing and resolution before comparing masks")
    area = count(reference)
    if area == 0:
        raise ValueError("The authored reference has no visible object")
    overlap = count(ImageChops.darker(reference, candidate))
    visible = count(candidate)
    return dict(reference_pixels=area, candidate_pixels=visible,
                reference_bounds=reference.getbbox(), candidate_bounds=candidate.getbbox(),
                missing_fraction=(area-overlap)/area, extra_fraction=(visible-overlap)/area,
                intersection_over_union=overlap/(area+visible-overlap))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("reference", type=Path)
    parser.add_argument("candidate", type=Path)
    parser.add_argument("--min-iou", type=float, required=True, help="Shot-specific accepted overlap, 0 to 1")
    args = parser.parse_args()
    if not 0 < args.min_iou <= 1:
        parser.error("--min-iou must be greater than zero and at most one")
    metrics = compare(read_mask(args.reference), read_mask(args.candidate))
    print(json.dumps(metrics, indent=2))
    raise SystemExit(metrics["intersection_over_union"] < args.min_iou)
