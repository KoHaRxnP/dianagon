import unittest

from scripts.numeric_to_dianagon import (
    LONG_MAX,
    LONG_MIN,
    SourceError,
    parse_source,
    translate_text,
)


class NumericTranslatorTests(unittest.TestCase):
    def test_example_syscall_62(self):
        self.assertEqual(
            translate_text("62 1 0\n"),
            "." * 62 + "!.!!;\n",
        )

    def test_negative_builtin_and_arguments(self):
        self.assertEqual(translate_text("-1\n"), ",!;\n")
        self.assertEqual(
            translate_text("-4 123\n"),
            ",,,," + "!" + "." * 123 + "!;\n",
        )

    def test_blank_lines_and_comments(self):
        self.assertEqual(
            translate_text("# heading\n\n62 1 0 # comment\n"),
            "." * 62 + "!.!!;\n",
        )

    def test_multiple_calls(self):
        self.assertEqual(
            translate_text("0\n1 2\n"),
            "!;\n.!..!;\n",
        )

    def test_rejects_more_than_six_arguments(self):
        with self.assertRaisesRegex(SourceError, "maximum is 7"):
            parse_source(["1 2 3 4 5 6 7 8"])

    def test_builtin_arity_and_unknown_builtin(self):
        with self.assertRaisesRegex(SourceError, "takes no arguments"):
            parse_source(["-1 7"])
        with self.assertRaisesRegex(SourceError, "requires exactly one"):
            parse_source(["-4"])
        with self.assertRaisesRegex(SourceError, "requires exactly one"):
            parse_source(["-5 1 2"])
        with self.assertRaisesRegex(SourceError, "unknown builtin"):
            parse_source(["-6"])

    def test_rejects_non_decimal_tokens(self):
        for token in ("0x10", "1_000", "abc", "--1"):
            with self.subTest(token=token), self.assertRaises(SourceError):
                parse_source([token])

    def test_long_range_for_arguments(self):
        self.assertEqual(parse_source([f"0 {LONG_MAX}"]), [(0, LONG_MAX)])
        self.assertEqual(parse_source([f"0 {LONG_MIN}"]), [(0, LONG_MIN)])
        with self.assertRaisesRegex(SourceError, "outside C long range"):
            parse_source([f"0 {LONG_MAX + 1}"])
        with self.assertRaisesRegex(SourceError, "outside C long range"):
            parse_source([f"0 {LONG_MIN - 1}"])

    def test_rejects_extremely_long_decimal(self):
        with self.assertRaises(SourceError):
            parse_source(["0 " + "9" * 5000])

    def test_repeat_limit(self):
        with self.assertRaisesRegex(SourceError, "raise --max-repeat"):
            translate_text("1001", max_repeat=1000)
        self.assertEqual(translate_text("3", max_repeat=3), "...!;\n")


if __name__ == "__main__":
    unittest.main()
