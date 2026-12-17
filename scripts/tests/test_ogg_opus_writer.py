"""Host test for the voice message files of the Waveshare ESP32-S3-ePaper-1.54."""

import os
import shlex
import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path


BOARD = Path(__file__).resolve().parents[2] / "main/boards/waveshare/esp32-s3-epaper-1.54"

DEMUXER = BOARD.parents[2] / "audio/demuxer"

DRIVER = r'''
#include "ogg_demuxer.h"
#include "ogg_opus_writer.h"
#undef NDEBUG
#include <cassert>
using Packets = std::vector<std::vector<uint8_t>>;
int main() {
    assert(ogg_opus::detail::Crc("123456789") == 0x89A1897Fu);
    assert(ogg_opus::SilentPacket({0x4B, 0x83, 1, 2}) == (std::vector<uint8_t>{0x4B, 0x03}));

    // 0x58: one 60 ms frame. Sizes around the 255 byte lacing limit, and one empty DTX packet.
    Packets packets;
    for (size_t size : {1, 254, 255, 256, 510, 700}) {
        packets.push_back(std::vector<uint8_t>(size, 7));
        packets.back()[0] = 0x58;
    }
    packets.push_back({});
    while (packets.size() < 40) packets.push_back({0x58, 1, 2, 3});

    const std::string ogg = ogg_opus::Write(packets, 60);
    Packets read;
    OggDemuxer demuxer;
    demuxer.OnPacket([&](const uint8_t* data, int rate, int duration, size_t size) {
        assert(rate == 16000 && duration == 60);
        read.emplace_back(data, data + size);
    });
    demuxer.Process(reinterpret_cast<const uint8_t*>(ogg.data()), ogg.size());
    assert(demuxer.Finish());
    packets[6] = {0x58};
    assert(read == packets);
}
'''


class OggOpusWriterTest(unittest.TestCase):
    def test_round_trip(self):
        compiler = shlex.split(os.environ.get("CXX", "c++"))
        if not compiler or shutil.which(compiler[0]) is None:
            self.skipTest("requires a host C++23 compiler")
        with tempfile.TemporaryDirectory() as directory:
            source = Path(directory) / "test.cc"
            source.write_text(DRIVER, encoding="utf-8")
            (Path(directory) / "esp_log.h").write_text(
                "#define ESP_LOGE(...)\n#define ESP_LOGW(...)\n#define ESP_LOGD(...)\n")
            executable = Path(directory) / "test"
            subprocess.run(
                compiler + ["-std=c++23", f"-I{BOARD}", f"-I{DEMUXER}",
                            f"-I{directory}", str(source), str(DEMUXER / "ogg_demuxer.cc"),
                            "-o", str(executable)], check=True)
            subprocess.run([str(executable)], check=True)


if __name__ == "__main__":
    unittest.main()
