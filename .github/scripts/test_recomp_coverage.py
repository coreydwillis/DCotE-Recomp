import unittest

from recomp_coverage import summarize


DISCOVERY = "functions: 17 (from data pointers 9, entry/calls/immediates 8)"
# translate32.c output captured by the Linux smoke test.
LAUNCHER = "translated 17 functions (0 native), 26 imports"
# recomp_w32.py reports the number of referenced import names separately.
STANDALONE = "translated 10 functions (2 native), 4 of 26 imports referenced"


class CoverageTests(unittest.TestCase):
    def test_launcher_log(self):
        lines = summarize(f"Starting conversion\r\n{DISCOVERY}\r\n{LAUNCHER}\r\nUNSUPPORTED:\r\n")
        self.assertEqual(lines[0], "Function entries emitted: 17 / 17 (100.00%)")
        self.assertEqual(lines[-1], "PE import slots: 26")

    def test_standalone_win32_log(self):
        lines = summarize(f"{DISCOVERY}\n  1/1 files\n{STANDALONE}")
        self.assertEqual(lines[0], "Function entries emitted: 10 / 17 (58.82%)")
        self.assertIn("Native replacements configured: 2", lines)
        self.assertIn("PE import slots: 26", lines)
        self.assertIn("Import names referenced: 4", lines)

    def test_incomplete_mixed_and_unrelated_logs(self):
        for log in (
            DISCOVERY,
            f"{DISCOVERY}\n{LAUNCHER}\n{DISCOVERY}",
            f"{LAUNCHER}\n{DISCOVERY}",
            f"{DISCOVERY}\ntranslated 18 functions (0 native), 26 imports",
            "functions: 17 (pdata 9, extra 8)\ntranslated 17 functions (0 native), 26 imports referenced",
        ):
            with self.subTest(log=log):
                with self.assertRaises(ValueError):
                    summarize(log)


if __name__ == "__main__":
    unittest.main()
