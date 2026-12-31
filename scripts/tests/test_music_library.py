"""Host test for the music library of the Waveshare ESP32-S3-ePaper-1.54."""

import os
import shlex
import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path


BOARD = Path(__file__).resolve().parents[2] / "main/boards/waveshare/esp32-s3-epaper-1.54"

DRIVER = r'''
#include "music_library.h"
#undef NDEBUG
#include <cassert>
int main() {
    using namespace music_library;
    assert(IsSong("tema.mp3") && IsSong("Tema.MP3") && !IsSong(".tema.mp3") && !IsSong("tema.wav") &&
           !IsSong("mp3") && !IsSong(""));
    assert(Title("Soda Stereo/01 - De música ligera.mp3") == "De música ligera");
    assert(Title("02_Persiana_americana.MP3") == "Persiana americana");
    assert(Title("1979.mp3") == "1979");
    assert(Title("Folklore/3) Zamba.mp3") == "Zamba");
    assert(Folder("a/b/c.mp3") == "a/b" && Folder("c.mp3").empty());
    const std::vector<std::string> songs = {"Folklore/Zamba de mi esperanza.mp3",
                                            "Soda Stereo/01 - De música ligera.mp3",
                                            "Soda_Stereo-Persiana_americana.mp3", "suelta.mp3"};
    assert(Find(songs, "").size() == 4);
    assert(Find(songs, "soda stereo") == (std::vector<size_t>{1, 2}));
    assert(Find(songs, "MUSICA ligera") == std::vector<size_t>{1});
    assert(Find(songs, "zamba esperanza") == std::vector<size_t>{0});
    assert(Find(songs, "los piojos").empty());
    std::vector<size_t> order = {0, 1, 2, 3};
    Shuffle(order, 7);
    std::vector<size_t> sorted = order;
    std::sort(sorted.begin(), sorted.end());
    assert(sorted == (std::vector<size_t>{0, 1, 2, 3}));
    const std::string text = Describe(songs, {0, 1, 2, 3}, 2);
    assert(text.find("4 canciones en carpetas: Folklore (1), Soda Stereo (1), sueltas (2).") == 0);
    assert(text.find("Por ejemplo: Zamba de mi esperanza, De música ligera.") != std::string::npos);
    assert(Describe(songs, {3}, 0) == "1 canción.");
}
'''


class MusicLibraryTest(unittest.TestCase):
    def test_find_and_describe(self):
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
