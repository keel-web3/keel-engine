import shutil
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

from PIL import Image, ImageDraw

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from compare_silhouettes import compare, read_mask
from review_frames import build, capture_cadence


class VisualReviewTest(unittest.TestCase):
    def test_points_to_the_gap_even_when_the_median_is_smooth(self):
        result = capture_cadence([0, .016, .032, .348, .364, .380])
        self.assertEqual(result["median_ms"], 16)
        self.assertEqual(result["longest_ms"], 316)
        self.assertEqual(result["longest_between_frames"], [2, 3])
        self.assertIsNone(capture_cadence([0]))
        with self.assertRaises(ValueError):
            capture_cadence([0, .1, .08])

    def test_collapse_at_side_view_preserves_height_but_loses_authored_volume(self):
        def limb(width):
            mask = Image.new("L", (40,100))
            ImageDraw.Draw(mask).rectangle((20-width//2, 10, 20+width//2, 90), fill=255)
            return mask
        ref = limb(12)
        self.assertEqual(compare(ref, ref)["intersection_over_union"], 1)
        flat = compare(ref, limb(2))
        self.assertLess(flat["intersection_over_union"], .25)
        self.assertGreater(flat["missing_fraction"], .75)
        self.assertEqual(flat["extra_fraction"], 0)
        self.assertEqual(compare(ref, Image.new("L",ref.size))["missing_fraction"], 1)

    def test_checks_registration_and_binary_inputs(self):
        with self.assertRaises(ValueError):
            compare(Image.new("L",(2,2)), Image.new("L",(3,3)))
        with tempfile.TemporaryDirectory() as name:
            file = Path(name)/"color.png"
            Image.new("L",(2,2),127).save(file)
            with self.assertRaises(ValueError):
                read_mask(file)

    @unittest.skipUnless(shutil.which("ffmpeg") and shutil.which("ffprobe"), "requires FFmpeg")
    def test_index_includes_the_final_partial_sheet_and_consecutive_timestamps(self):
        with tempfile.TemporaryDirectory() as name:
            root = Path(name)
            ref, clip = root/"ref.png", root/"clip.mkv"
            Image.new("RGB",(32,32),"pink").save(ref)
            subprocess.run(["ffmpeg","-v","error","-loop","1","-framerate","10","-i",str(ref),
                            "-frames:v","9","-c:v","ffv1",str(clip)],check=True)
            result = build(clip, ref, root/"review", "test-source")
            self.assertEqual(result["timestamps"], [i/10 for i in range(9)])
            self.assertEqual(result["identical_thumbnail_runs"], [[0, 8]])
            self.assertEqual(result["capture_cadence"]["median_ms"], 100)
            self.assertEqual(result["sheets"], ["frames-00000-00007.jpg","frames-00008-00008.jpg"])
            with self.assertRaises(ValueError):
                build(clip, ref, root/"review", "another-source")


if __name__ == "__main__":
    unittest.main()
