"""Host test for the SHTC3 conversions of the Waveshare ESP32-S3-ePaper-1.54."""

import os
import shlex
import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path


BOARD = Path(__file__).resolve().parents[2] / "main/boards/waveshare/esp32-s3-epaper-1.54"

DRIVER = r'''
#include "climate_math.h"
#undef NDEBUG
#include <cassert>
using namespace climate_math;
int main() {
    const uint8_t sample[] = {0xBE, 0xEF};
    assert(Crc8(sample, 2) == 0x92);  // Example from the Sensirion datasheets

    uint8_t frame[] = {0x66, 0x66, 0, 0x80, 0x00, 0};
    frame[2] = Crc8(frame, 2);
    frame[5] = Crc8(frame + 3, 2);
    const auto climate = Decode(frame);
    assert(climate && std::fabs(climate->temperature - 25) < 0.01f);
    assert(std::fabs(climate->humidity - 50) < 0.01f);
    frame[5] ^= 1;
    assert(!Decode(frame));

    const auto same = RemoveSelfHeating({30, 50}, 0);
    assert(same.temperature == 30 && std::fabs(same.humidity - 50) < 0.01f);
    const auto cooler = RemoveSelfHeating({30, 50}, 4);
    assert(cooler.temperature == 26 && cooler.humidity > 62 && cooler.humidity < 64);
    assert(RemoveSelfHeating({30, 95}, 4).humidity == 100);

    assert(Steady(24, 24.6f, 0.7f) == 24 && Steady(24, 24.8f, 0.7f) == 25);
    assert(Decimal(24.46f) == "24,5" && Decimal(-3) == "-3,0");
}
'''


class ClimateMathTest(unittest.TestCase):
    def test_conversions(self):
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
