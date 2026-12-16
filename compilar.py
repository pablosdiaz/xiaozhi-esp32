#!/usr/bin/env python3
"""Compila el asistente en español para la Waveshare ESP32-S3-ePaper-1.54 V2.

Uso: python compilar.py [opciones extra de scripts/build.py]
Antes hay que activar el entorno de ESP-IDF (6.1 recomendado).
"""
import subprocess
import sys
from pathlib import Path

RAIZ = Path(__file__).resolve().parent
PLACA = "waveshare/esp32-s3-epaper-1.54"
VARIANTE = "esp32-s3-epaper-1.54-v2"
IDIOMA = "es-ES"

comando = [
    sys.executable, str(RAIZ / "scripts" / "build.py"), PLACA,
    "--name", VARIANTE, "--language", IDIOMA, *sys.argv[1:],
]
sys.exit(subprocess.call(comando, cwd=RAIZ))
