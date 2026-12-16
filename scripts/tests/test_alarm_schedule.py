"""Host test for the wake-up schedule of the Waveshare ESP32-S3-ePaper-1.54."""

import os
import shlex
import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path


BOARD = Path(__file__).resolve().parents[2] / "main/boards/waveshare/esp32-s3-epaper-1.54"

DRIVER = r'''
#include "alarm_schedule.h"
#undef NDEBUG
#include <cassert>
using namespace alarm_schedule;
int main() {
    const int64_t tuesday = 1797292800;  // 2026-12-15 00:00
    const int64_t now = tuesday + 22 * 3600 + 50 * 60;
    assert(Weekday(tuesday) == 2);
    assert(TimeText(now) == "22:50" && TimeText(tuesday) == "00:00");

    assert(NextOccurrence(now, 23, 0, Repeat::kOnce) == tuesday + 23 * 3600);
    // The current minute has already started, so it means tomorrow.
    assert(NextOccurrence(now, 22, 50, Repeat::kOnce) == now + kSecondsPerDay);
    const int64_t seven = NextOccurrence(now, 7, 0, Repeat::kDaily);
    assert(seven == tuesday + kSecondsPerDay + 7 * 3600);
    assert(DayText(now, seven) == "mañana" && DayText(now, now) == "hoy");

    const int64_t saturday = NextOccurrence(now, 8, 0, Repeat::kWeekends);
    assert(Weekday(saturday) == 6 && DayText(now, saturday) == "sábado");
    const int64_t friday = saturday - kSecondsPerDay;
    assert(Weekday(NextOccurrence(friday, 8, 0, Repeat::kWeekdays)) == 1);

    assert(ParseRepeat("weekdays") == Repeat::kWeekdays && !ParseRepeat("x"));
}
'''


class AlarmScheduleTest(unittest.TestCase):
    def test_schedule(self):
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
