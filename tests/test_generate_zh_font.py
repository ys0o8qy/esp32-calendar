import importlib.util
import pathlib
import sys
import unittest
from unittest import mock


ROOT = pathlib.Path(__file__).resolve().parents[1]
SCRIPT = ROOT / "scripts" / "generate-zh-font.py"


def load_generator():
    spec = importlib.util.spec_from_file_location("generate_zh_font", SCRIPT)
    module = importlib.util.module_from_spec(spec)
    sys.modules[spec.name] = module
    spec.loader.exec_module(module)
    return module


class GenerateZhFontTests(unittest.TestCase):
    def test_extracts_ascii_digits_and_status_letters_for_mixed_labels(self):
        generator = load_generator()

        chars = set(generator.extract_chars())

        for char in "0123456789WiFiNTPRTC:%-C.°":
            self.assertIn(char, chars)

    def test_scans_calendar_home_text_for_font_coverage(self):
        generator = load_generator()

        self.assertIn(generator.CALENDAR_HOME_SRC / "calendar_board_data.c", generator.SOURCE_PATHS)
        self.assertIn(generator.CALENDAR_HOME_SRC / "calendar_home.c", generator.SOURCE_PATHS)
        self.assertIn(generator.ROOT / "main/main.c", generator.SOURCE_PATHS)
        self.assertIn(generator.ROOT / "sim/main_sdl.c", generator.SOURCE_PATHS)

    def test_builds_lvgl_font_converter_command_for_calendar_subset(self):
        generator = load_generator()

        cmd = generator.build_lv_font_conv_command(["A", "天"])

        self.assertEqual(cmd[0], "lv_font_conv")
        self.assertIn("--format", cmd)
        self.assertIn("lvgl", cmd)
        self.assertIn("--bpp", cmd)
        self.assertIn("1", cmd)
        self.assertIn("--size", cmd)
        self.assertIn("10", cmd)
        font_args = [cmd[index + 1] for index, value in enumerate(cmd) if value == "--font"]
        self.assertEqual(font_args, ["assets/fonts/fusion-pixel-10px-monospaced-zh_hans.ttf"])
        self.assertFalse(any(pathlib.Path(font_arg).is_absolute() for font_arg in font_args))
        symbol_args = [cmd[index + 1] for index, value in enumerate(cmd) if value == "--symbols"]
        self.assertEqual(symbol_args, ["A天"])
        output_arg = cmd[cmd.index("-o") + 1]
        self.assertEqual(output_arg, "components/calendar_home/src/calendar_font_zh.c")
        self.assertFalse(pathlib.Path(output_arg).is_absolute())
        self.assertIn("--lv-font-name", cmd)
        self.assertIn("calendar_font_zh_16", cmd)
        self.assertNotIn("--lv-fallback", cmd)
        self.assertNotIn("lv_font_montserrat_16", cmd)

    def test_uses_fusion_pixel_font_source(self):
        generator = load_generator()

        self.assertEqual(generator.FONT_SOURCE.name, "fusion-pixel-10px-monospaced-zh_hans.ttf")
        self.assertIn("assets/fonts", generator.FONT_SOURCE.as_posix())

    def test_generates_bold_digit_fonts_for_rlcd_large_numbers(self):
        generator = load_generator()

        variants = {variant["name"]: variant for variant in generator.NUMERIC_FONT_VARIANTS}
        self.assertIn("calendar_font_digits_84", variants)
        self.assertIn("calendar_font_digits_36", variants)
        self.assertEqual(
            variants["calendar_font_digits_84"]["output"].name,
            "calendar_font_digits_84.c",
        )
        self.assertEqual(
            variants["calendar_font_digits_36"]["output"].name,
            "calendar_font_digits_36.c",
        )
        self.assertIn(":", variants["calendar_font_digits_84"]["symbols"])
        self.assertIn(".", variants["calendar_font_digits_36"]["symbols"])
        self.assertIn("°", variants["calendar_font_digits_36"]["symbols"])
        self.assertIn("%", variants["calendar_font_digits_36"]["symbols"])
        self.assertGreaterEqual(variants["calendar_font_digits_84"]["stroke"], 8)
        self.assertGreaterEqual(variants["calendar_font_digits_36"]["stroke"], 4)

    def test_bold_digit_font_renderer_packs_1bpp_glyphs(self):
        generator = load_generator()

        glyph = generator.render_digit_glyph("8", width=44, height=80, stroke=10)
        packed = generator.pack_1bpp_bitmap(glyph)

        self.assertEqual(len(glyph), 80)
        self.assertTrue(all(len(row) == 44 for row in glyph))
        self.assertGreater(sum(sum(row) for row in glyph), 44 * 80 * 0.35)
        self.assertEqual(len(packed), (44 * 80 + 7) // 8)

    def test_bold_digit_font_renderer_draws_hollow_degree_dot_and_percent(self):
        generator = load_generator()

        percent = generator.render_digit_glyph("%", width=20, height=34, stroke=4)
        degree = generator.render_digit_glyph("°", width=10, height=34, stroke=4)
        dot = generator.render_digit_glyph(".", width=5, height=34, stroke=4)

        self.assertEqual(degree[5][5], 0)  # hollow interior of degree ring
        self.assertGreater(sum(sum(row) for row in degree[:12]), 30)
        self.assertGreater(sum(sum(row) for row in dot[-6:]), 16)
        self.assertGreater(sum(sum(row) for row in percent[:10]), 20)
        self.assertGreater(sum(sum(row) for row in percent[-10:]), 20)

    def test_generate_font_runs_lvgl_converter_and_writes_header(self):
        generator = load_generator()

        with mock.patch.object(generator.subprocess, "run") as run:
            with mock.patch.object(generator, "write_numeric_font_file") as write_numeric:
                generator.generate_font(["A", "天"])

        self.assertEqual(run.call_count, 2)
        self.assertEqual(write_numeric.call_count, 2)
        self.assertTrue(all(call.args[0][0] == "lv_font_conv" for call in run.call_args_list))
        self.assertTrue(all(call.kwargs["cwd"] == generator.ROOT for call in run.call_args_list))
        commands = [call.args[0] for call in run.call_args_list]
        outputs = [cmd[cmd.index("-o") + 1] for cmd in commands]
        self.assertEqual(
            outputs,
            [
                "components/calendar_home/src/calendar_font_zh.c",
                "components/calendar_home/src/calendar_font_zh_20.c",
            ],
        )
        generated_names = [call.args[0]["name"] for call in write_numeric.call_args_list]
        self.assertEqual(generated_names, ["calendar_font_digits_84", "calendar_font_digits_36"])
        self.assertTrue(generator.OUTPUT_H.exists())
        header = generator.OUTPUT_H.read_text(encoding="utf-8")
        self.assertIn("LV_FONT_DECLARE(calendar_font_zh_16);", header)
        self.assertIn("LV_FONT_DECLARE(calendar_font_zh_20);", header)
        self.assertIn("LV_FONT_DECLARE(calendar_font_digits_84);", header)
        self.assertIn("LV_FONT_DECLARE(calendar_font_digits_36);", header)


if __name__ == "__main__":
    unittest.main()
