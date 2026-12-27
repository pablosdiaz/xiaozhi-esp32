"""Host test for the battery saving mode of the Waveshare ESP32-S3-ePaper-1.54."""

import os
import shlex
import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path


BOARD = Path(__file__).resolve().parents[2] / "main/boards/waveshare/esp32-s3-epaper-1.54"

DRIVER = r'''
#include "rest_policy.h"
#undef NDEBUG
#include <cassert>
using A = RestPolicy::Action;
struct Sim {
    RestPolicy policy;
    RestPolicy::Input in;
    int64_t now = 0;
    // Runs until something happens and checks that it takes about `ms`
    void Expect(A action, int64_t ms) {
        const int64_t start = now;
        while (now - start <= ms + 500) {
            now += 250;
            const A got = policy.Update(in, now);
            if (got != A::kNone) {
                assert(got == action && now - start >= ms - 250);
                return;
            }
        }
        assert(false);
    }
    void Quiet(int64_t ms) {
        for (int64_t end = now + ms; now < end;) assert(policy.Update(in, now += 250) == A::kNone);
    }
    void Rest() {
        in.connected = true;
        Expect(A::kPauseNetwork, RestPolicy::kIdleMs);
        Expect(A::kStopWifi, 0);
        in.connected = false;
        assert(policy.IsResting());
    }
};
int main() {
    {   // Button: connect, talk, rest again after the conversation
        Sim s;
        s.in.busy = true;
        s.Quiet(60000);
        assert(!s.policy.Press());
        s.in.busy = false;
        s.Rest();
        s.Quiet(3600 * 1000);  // Nothing to check
        assert(s.policy.Press() && s.policy.Press());
        s.Expect(A::kStartWifi, 0);
        s.Quiet(3000);
        s.in.connected = true;
        s.Expect(A::kStartChat, 0);
        assert(!s.policy.Press());
        s.in.busy = true;
        s.Quiet(60000);
        s.in.busy = false;
        s.Rest();
    }
    {   // No Wi-Fi: report it once and rest
        Sim s;
        s.Rest();
        s.policy.Press();
        s.Expect(A::kStartWifi, 0);
        s.Expect(A::kReportNoWifi, RestPolicy::kConnectMs);
        s.Quiet(60000);
    }
    {   // Wait for a request, or cancel the rest if a conversation starts
        Sim s;
        s.in.network_in_use = true;
        s.Expect(A::kPauseNetwork, RestPolicy::kIdleMs);
        assert(!s.policy.Press());
        s.in.busy = true;
        s.Expect(A::kResumeNetwork, 0);
        s.in.busy = false;
        s.Expect(A::kPauseNetwork, RestPolicy::kIdleMs);
        s.Expect(A::kStopWifi, RestPolicy::kDrainMs);
    }
    {   // Checks: nothing new, a message, no Wi-Fi, and the button in the middle
        Sim s;
        s.in.wants_checks = true;
        s.Rest();
        s.Expect(A::kStartWifi, RestPolicy::kCheckEveryMs);
        s.in.connected = true;
        s.Expect(A::kCheck, 0);
        s.in.checked = true;
        s.Expect(A::kPauseNetwork, 0);
        s.Expect(A::kStopWifi, 0);
        s.in.connected = s.in.checked = false;
        s.Expect(A::kStartWifi, RestPolicy::kCheckEveryMs);
        s.Expect(A::kStopWifi, RestPolicy::kConnectMs);
        s.Expect(A::kStartWifi, RestPolicy::kCheckEveryMs);
        s.Quiet(15000);
        assert(s.policy.Press());
        s.Quiet(15000);
        s.in.connected = true;
        s.Expect(A::kStartChat, 0);
        s.Rest();
        s.Expect(A::kStartWifi, RestPolicy::kCheckEveryMs);
        s.in.connected = true;
        s.Expect(A::kCheck, 0);
        s.in.busy = true;
        s.Expect(A::kResumeNetwork, 0);
    }
    {   // Turned off
        Sim s;
        s.in.enabled = false;
        s.Quiet(3600 * 1000);
    }
}
'''


class RestPolicyTest(unittest.TestCase):
    def test_policy(self):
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
