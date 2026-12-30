"""Host test for the Wi-Fi update of the Waveshare ESP32-S3-ePaper-1.54."""

import os
import shlex
import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path


BOARD = Path(__file__).resolve().parents[2] / "main/boards/waveshare/esp32-s3-epaper-1.54"

DRIVER = r'''
#include "update_version.h"
#undef NDEBUG
#include <cassert>
int main() {
    using namespace update_version;
    assert(Parse("16\n") == 16 && Parse("7") == 7 && Parse(" 120 \r\n") == std::nullopt);
    assert(Parse("120\r\n") == 120);
    assert(!Parse("") && !Parse("0") && !Parse("-3") && !Parse("1a") && !Parse("<html>"));
    assert(!Parse("9999999999"));
    assert(IsSafeRedirect("https://release-assets.githubusercontent.com/x?sig=1"));
    assert(!IsSafeRedirect("http://evil/x.bin") && !IsSafeRedirect("/relative") && !IsSafeRedirect("https://"));
    assert(!IsSafeRedirect("https://a.com/x\r\nHost: b"));
    assert(ReleaseUrl("pablosdiaz/xiaozhi-esp32", 16, "xiaozhi.bin") ==
           "https://github.com/pablosdiaz/xiaozhi-esp32/releases/download/asistente-16/xiaozhi.bin");
    assert(LatestUrl("o/r", "version.txt") == "https://github.com/o/r/releases/latest/download/version.txt");
}
'''


class UpdateVersionTest(unittest.TestCase):
    def test_version_and_addresses(self):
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
