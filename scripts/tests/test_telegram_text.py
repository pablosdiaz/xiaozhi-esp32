"""Host test for the Telegram text helpers of the Waveshare ESP32-S3-ePaper-1.54."""

import os
import shlex
import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path


BOARD = Path(__file__).resolve().parents[2] / "main/boards/waveshare/esp32-s3-epaper-1.54"

DRIVER = r'''
#include "telegram_text.h"
#undef NDEBUG
#include <cassert>
using namespace telegram_text;
int main() {
    const std::string secret(35, 'A');
    assert(IsValidToken("123456789:" + secret));
    assert(!IsValidToken("123456789" + secret) && !IsValidToken("12a456789:" + secret));
    assert(!IsValidToken("123456789:" + secret + "/x") && !IsValidToken("123456789:AA"));

    const std::string body = "nombre=Jos%C3%A9+Luis&clave=+12%3Aab%20&mal=%zz%4";
    assert(FormField(body, "nombre") == "José Luis");
    assert(FormField(body, "clave") == "12:ab");
    assert(FormField(body, "mal") == "%zz%4");
    assert(FormField(body, "otro").empty() && FormField("", "x").empty());

    assert(EscapeHtml("<a href='x'>&") == "&lt;a href=&#39;x&#39;&gt;&amp;");

    assert(IsSamePerson(" PABLO ", "Pablo") && IsSamePerson("pablo", "Pablo Díaz"));
    assert(IsSamePerson("JOSÉ", "jose") && IsSamePerson("Ñata", "nata"));
    assert(!IsSamePerson("Pablito", "Pablo") && !IsSamePerson("Pab", "Pablo"));
    assert(!IsSamePerson("", "Pablo"));
}
'''


class TelegramTextTest(unittest.TestCase):
    def test_helpers(self):
        compiler = shlex.split(os.environ.get("CXX", "c++"))
        if not compiler or shutil.which(compiler[0]) is None:
            self.skipTest("requires a host C++23 compiler")
        with tempfile.TemporaryDirectory() as directory:
            source = Path(directory) / "test.cc"
            source.write_text(DRIVER, encoding="utf-8")
            executable = Path(directory) / "test"
            subprocess.run(
                compiler + ["-std=c++23", "-Wall", "-Werror", f"-I{BOARD}", str(source),
                            "-o", str(executable)], check=True)
            subprocess.run([str(executable)], check=True)


if __name__ == "__main__":
    unittest.main()
