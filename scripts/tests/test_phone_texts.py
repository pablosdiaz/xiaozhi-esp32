"""Host test for the text helpers of the Android app (Asistente Celular): WhatsApp numbers, links
and matching of names. Needs a JDK.
"""

import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
APP = ROOT / "android/src/com/pablosdiaz/asistentecelular"

DRIVER = r'''package com.pablosdiaz.asistentecelular;
public class T{static void ok(boolean b,String m){if(!b)throw new AssertionError(m);}
public static void main(String[] a){
ok("5493816616983".equals(Textos.numeroDeWhatsApp("5493816616983@s.whatsapp.net")),"jid");
ok(Textos.numeroDeWhatsApp("120363@g.us")==null&&Textos.numeroDeWhatsApp(null)==null&&Textos.numeroDeWhatsApp("abc@s.whatsapp.net")==null&&Textos.numeroDeWhatsApp("5493816616983@s.whatsapp.netx")==null,"no");
String u=Textos.enlaceWhatsApp("5493816616983","Hola Juan, ¿venís mañana? 50% & listo");System.out.println(u);
ok(u.equals("https://api.whatsapp.com/send?phone=5493816616983&text=Hola%20Juan%2C%20%C2%BFven%C3%ADs%20ma%C3%B1ana%3F%2050%25%20%26%20listo"),"url");
ok(Textos.mismo("  hola   que\ntal ","hola que tal")&&!Textos.mismo("Mensaje","hola"),"mismo");
ok(Textos.finalDe("5493816616983").equals("6983"),"fin");
ok(Textos.buscar(java.util.List.of("Laura Albornoz","Lautaro","Mamá"),"laura").equals(java.util.List.of(0)),"buscar");
ok(Textos.buscar(java.util.List.of("Laura Albornoz","Lautaro"),"lau").size()==2,"varios");
ok("3816616983".equals(Textos.numeroDeTelefono(" 381 661-6983 ")),"tel");
ok("+5493816616983".equals(Textos.numeroDeTelefono("+54 9 (381) 661.6983")),"tel+");
ok("911".equals(Textos.numeroDeTelefono("911")),"corto");
ok(Textos.numeroDeTelefono("12")==null&&Textos.numeroDeTelefono("381 abc")==null&&Textos.numeroDeTelefono("+")==null&&Textos.numeroDeTelefono("1234567890123456")==null&&Textos.numeroDeTelefono("3+81")==null&&Textos.numeroDeTelefono(null)==null,"mal");
ok(Textos.cifras("+543").equals("más 5 4 3"),"cifras");
ok(Textos.mismoTelefono("+5493816616983","3816616983")&&!Textos.mismoTelefono("3816616983","3816616984")&&!Textos.mismoTelefono("911","911"),"mismoTel");
System.out.println("OK");}}
'''


class PhoneTextsTest(unittest.TestCase):
    def test_whatsapp_helpers(self):
        if not shutil.which("javac"):
            self.skipTest("javac not found")
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory)
            (path / "T.java").write_text(DRIVER, encoding="utf-8")
            subprocess.run(["javac", "-encoding", "UTF-8", "-d", str(path), str(path / "T.java"),
                            str(APP / "Textos.java")], check=True)
            result = subprocess.run(["java", "-cp", str(path), "com.pablosdiaz.asistentecelular.T"],
                                    capture_output=True, text=True)
            self.assertEqual(result.returncode, 0, result.stderr)
            self.assertIn("OK", result.stdout)


if __name__ == "__main__":
    unittest.main()
