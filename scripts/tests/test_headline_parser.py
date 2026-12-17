"""Host test for the headline parser of the Waveshare ESP32-S3-ePaper-1.54."""

import os
import shlex
import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path


BOARD = Path(__file__).resolve().parents[2] / "main/boards/waveshare/esp32-s3-epaper-1.54"

DRIVER = r'''
#include "headline_parser.h"
#undef NDEBUG
#include <cassert>
int main() {
    const std::string page =
        "<html><style>h2>a{color:red}</style><SCRIPT>var a='<h2>Esto no es un titular, es codigo"
        "</h2>';if(a<b){}</SCRIPT ><h2 class=\"x\">Deportes</h2>"
        "<h2 class='t'>\n <a href=\"/nota/1\">Diputados dio media sanci&oacute;n: &quot;Es "
        "hist&#243;rico&quot;</a>\n</h2><h3>Una bajada larga que no es un titular principal</h3>"
        "<a><h2>Dos muertos<br>y siete heridos en la ruta &#x2018;38&#x2019;</h2></a>"
        "<h2>Dos muertos<br>y siete heridos en la ruta &#x2018;38&#x2019;</h2>"
        "<h2>El clásico tucumano vuelve con visitantes</h2>"
        "<h2>Este cuarto titular ya no debe aparecer</h2>";
    // The result cannot depend on how the network splits the page
    for (size_t step : {size_t(1), size_t(7), page.size()}) {
        HeadlineParser parser(3);
        for (size_t i = 0; i < page.size(); i += step) {
            parser.Feed(std::string_view(page).substr(i, step));
        }
        assert(parser.done());
        const auto& titles = parser.headlines();
        assert(titles.size() == 3);
        assert(titles[0] == "Diputados dio media sanción: \"Es histórico\"");
        assert(titles[1] == "Dos muertos y siete heridos en la ruta ‘38’");
        assert(titles[2] == "El clásico tucumano vuelve con visitantes");
    }
    HeadlineParser broken(5);
    broken.Feed("<h2>Un titular que nunca termina porque se corta la red");
    assert(broken.headlines().empty());
}
'''


class HeadlineParserTest(unittest.TestCase):
    def test_front_page(self):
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
