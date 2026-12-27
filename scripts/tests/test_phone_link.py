"""Host test for the encrypted link between the Waveshare ESP32-S3-ePaper-1.54 and the phone app.

Runs the app's real server in a JVM and talks to it with the firmware's real encryption, so both
sides have to agree. Needs a JDK, a C++23 compiler and the PSA Crypto headers (libmbedtls-dev).
"""

import shutil
import subprocess
import tempfile
import unittest
import urllib.error
import urllib.request
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
BOARD = ROOT / "main/boards/waveshare/esp32-s3-epaper-1.54"
APP = ROOT / "android/src/com/pablosdiaz/asistentecelular"
KEY = "00112233445566778899aabbccddeeff"

CIPHER = r'''
#include "phone_crypto.h"
#include <cstdio>
#include <iostream>
#include <iterator>
#include <random>
using namespace phone_crypto;
int main(int argc, char** argv) {
    if (argc != 4 || IsHex128("00112233445566778899AABBCCDDEEFF") || IsHex128("00")) return 2;
    const auto key = ParseKey(argv[2]);
    if (!key || ToHex(key->data(), key->size()) != argv[2]) return 2;
    const std::string input{std::istreambuf_iterator<char>(std::cin), {}};
    std::optional<std::string> output;
    if (argv[1][0] == 's') {
        std::random_device random;
        Iv iv;
        for (auto& byte : iv) byte = random();
        output = Seal(*key, iv, argv[3], input);
    } else {
        output = Open(*key, argv[3], input);
    }
    if (!output) return 1;
    std::fwrite(output->data(), 1, output->size(), stdout);
}
'''

SERVER = r'''
package com.pablosdiaz.asistentecelular;
import java.util.Arrays;
import java.util.List;
public class Prueba {
    static void igual(Object a, Object b) {
        if (!a.equals(b)) throw new AssertionError(a + " != " + b);
    }
    public static void main(String[] args) throws Exception {
        List<String> apps = Arrays.asList("WhatsApp Business", "WhatsApp", "Teléfono", "Cámara",
                "Google Fotos", "Google Maps");
        igual(Textos.buscar(apps, "whats app"), List.of(1));
        igual(Textos.buscar(apps, "telefono"), List.of(2));
        igual(Textos.buscar(apps, "Whats"), List.of(0, 1));
        igual(Textos.buscar(apps, "maps"), List.of(5));
        igual(Textos.buscar(apps, "¿?"), List.of());
        igual(Textos.buscar(apps, "banco"), List.of());
        igual(Textos.recortar("ab😀c", 3), "ab… (sigue)");
        new Servidor(new Canal(args[0]), (accion, dato) -> {
            if (accion.equals("eco")) return dato;
            if (accion.equals("roto")) throw new IllegalStateException();
            throw new Servidor.Falla("no se puede");
        }, Servidor.PUERTO);
        System.out.println("listo");
        System.in.read();
    }
}
'''


class PhoneLinkTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        if not (shutil.which("javac") and shutil.which("g++")):
            raise unittest.SkipTest("requires a JDK and g++")
        directory = tempfile.TemporaryDirectory()
        cls.addClassCleanup(directory.cleanup)
        path = Path(directory.name)
        (path / "cipher.cc").write_text(CIPHER, encoding="utf-8")
        built = subprocess.run(["g++", "-std=c++23", "-Wall", "-Werror", f"-I{BOARD}",
                                str(path / "cipher.cc"), "-o", str(path / "cipher"),
                                "-lmbedcrypto"], capture_output=True, text=True)
        if "psa/crypto.h: No such file" in built.stderr:
            raise unittest.SkipTest("requires libmbedtls-dev")
        assert built.returncode == 0, built.stderr
        (path / "Prueba.java").write_text(SERVER, encoding="utf-8")
        subprocess.run(["javac", "-encoding", "UTF-8", "-d", str(path), str(path / "Prueba.java"),
                        *(str(APP / f"{name}.java") for name in ("Canal", "Servidor", "Textos"))],
                       check=True)
        server = subprocess.Popen(
            ["java", "-cp", str(path), "com.pablosdiaz.asistentecelular.Prueba", KEY],
            stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True)
        cls.addClassCleanup(server.communicate, "\n")
        assert server.stdout.readline().strip() == "listo"
        cls.cipher_path = str(path / "cipher")

    def cipher(self, mode, context, data, key=KEY):
        return subprocess.run([self.cipher_path, mode, key, context], input=data,
                              stdout=subprocess.PIPE, check=True).stdout

    def http(self, path, data=None):
        opener = urllib.request.build_opener(urllib.request.ProxyHandler({}))
        try:
            with opener.open("http://127.0.0.1:7345" + path, data, timeout=10) as response:
                return response.status, response.read()
        except urllib.error.HTTPError as error:
            return error.code, error.read()

    def ask(self, text):
        challenge = self.http("/desafio")[1].decode()
        status, body = self.http("/orden", self.cipher("s", "orden" + challenge, text.encode()))
        self.assertEqual(status, 200)
        return self.cipher("o", "respuesta" + challenge, body).decode()

    def test_requests(self):
        self.assertEqual(self.ask("eco\nñandú\n¿qué?"), "ok\nñandú\n¿qué?")
        self.assertEqual(self.ask("eco"), "ok\n")
        self.assertEqual(self.ask("nada"), "error\nno se puede")
        self.assertTrue(self.ask("roto").startswith("error\n"))

    def test_rejects_strangers(self):
        challenge = self.http("/desafio")[1].decode()
        wrong = self.cipher("s", "orden" + challenge, b"eco\nx", key="f" * 32)
        self.assertEqual(self.http("/orden", wrong), (403, b""))
        self.assertEqual(self.http("/orden", b"eco\nx"), (403, b""))
        good = self.cipher("s", "orden" + challenge, b"eco\nx")
        tampered = good[:-1] + bytes([good[-1] ^ 1])
        self.assertEqual(self.http("/orden", tampered)[0], 403)
        self.assertEqual(self.http("/orden", good)[0], 200)
        self.assertEqual(self.http("/orden", good)[0], 403, "a request must work only once")
        invented = self.cipher("s", "orden" + "0" * 32, b"eco\nx")
        self.assertEqual(self.http("/orden", invented)[0], 403)

    def test_bad_http(self):
        self.assertEqual(self.http("/")[0], 404)
        self.assertEqual(self.http("/orden", b"x" * 2100)[0], 400)
        self.assertEqual(self.ask("eco\nsigue"), "ok\nsigue")


if __name__ == "__main__":
    unittest.main()
