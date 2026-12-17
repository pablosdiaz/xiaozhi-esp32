"""Host test for the infrared codes of the Waveshare ESP32-S3-ePaper-1.54."""

import os
import shlex
import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path


BOARD = Path(__file__).resolve().parents[2] / "main/boards/waveshare/esp32-s3-epaper-1.54"

DRIVER = r'''
#include "ir_code.h"
#undef NDEBUG
#include <cassert>
int main() {
    // NEC frame as a receiver delivers it: long marks, short spaces and some noise
    auto receive = [](uint32_t code, int excess, int noise) {
        std::vector<uint16_t> times = {uint16_t(9000 + excess), uint16_t(4500 - excess)};
        for (int bit = 0; bit < 32; ++bit) {
            const int jitter = (bit * 7 % 5 - 2) * noise;
            times.push_back(560 + excess + jitter);
            times.push_back(((code >> bit & 1) ? 1690 : 560) - excess - jitter);
        }
        times.push_back(560 + excess);
        return times;
    };
    auto times = receive(0x20DF10EF, 70, 20);
    times.push_back(30000);  // Silence after the last mark
    assert(ir_code::Clean(times) && times.size() == 67);
    for (int bit = 0; bit < 32; ++bit) {
        const int mark = times[2 + 2 * bit], space = times[3 + 2 * bit];
        const int expected = (0x20DF10EF >> bit & 1) ? 1690 : 560;
        assert(std::abs(mark - 560) < 60 && std::abs(space - expected) < 60);
    }
    assert(std::abs(times[0] - 9000) < 60 && std::abs(times[1] - 4500) < 60);

    std::vector<uint16_t> repeat = {9000, 2250, 560};
    assert(!ir_code::Clean(repeat));
    std::vector<uint16_t> noise;
    for (int i = 0; i < 61; ++i) noise.push_back(uint16_t(100 + i * 450));
    assert(!ir_code::Clean(noise));

    const IrButton button{"televisión", "encender y apagar", times};
    const std::string data = ir_code::Pack(button);
    assert(data.size() < 100);
    const auto read = ir_code::Unpack(data);
    assert(read && read->device == button.device && read->button == button.button);
    assert(read->times == times);
    for (size_t size = 0; size < data.size(); ++size) {
        assert(!ir_code::Unpack(std::string_view(data).substr(0, size)));
    }
    assert(!ir_code::Unpack(data + "x"));

    std::vector<uint16_t> air = {3500, 1750};
    for (int i = 0; i < 145; ++i) {
        air.push_back(450);
        air.push_back(i % 3 ? 420 : 1300);
    }
    air.push_back(450);
    assert(ir_code::Clean(air));
    assert(ir_code::Unpack(ir_code::Pack({"aire", "frío 24", air}))->times == air);
}
'''


class IrCodeTest(unittest.TestCase):
    def test_learn_and_store(self):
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
