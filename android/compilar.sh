#!/usr/bin/env bash
# Compila la aplicación para Android con las herramientas del SDK, sin Gradle ni dependencias.
# Uso: ANDROID_HOME=/ruta/al/sdk ./android/compilar.sh [carpeta de salida]
set -euo pipefail

salida=$(mkdir -p "${1:-salida}" && cd "${1:-salida}" && pwd)
cd "$(dirname "$0")"
sdk=${ANDROID_HOME:?Falta ANDROID_HOME}
herramientas=$(find "$sdk/build-tools" -mindepth 1 -maxdepth 1 -type d | grep -E '/[0-9.]+$' | sort -V | tail -1)
plataforma=$(find "$sdk/platforms" -mindepth 1 -maxdepth 1 -type d | grep -E '/android-[0-9.]+$' | sort -V | tail -1)
android_jar="$plataforma/android.jar"
echo "Con $herramientas y $plataforma"

obra=$(mktemp -d)  # Queda en la carpeta temporal del sistema
"$herramientas/aapt2" compile --dir res -o "$obra/res.zip"
"$herramientas/aapt2" link -I "$android_jar" --manifest AndroidManifest.xml \
    -o "$obra/base.apk" "$obra/res.zip"
mkdir "$obra/clases"
find src -name '*.java' -print0 | xargs -0 javac -encoding UTF-8 -source 11 -target 11 \
    -Xlint:-options -classpath "$android_jar" -d "$obra/clases"
find "$obra/clases" -name '*.class' -print0 | xargs -0 "$herramientas/d8" --release \
    --min-api 26 --lib "$android_jar" --output "$obra"
(cd "$obra" && zip -q base.apk classes.dex)
"$herramientas/zipalign" -f 4 "$obra/base.apk" "$obra/alineada.apk"

# Firma de prueba, nueva en cada compilación salvo que se indique FIRMA.
firma=${FIRMA:-$obra/prueba.keystore}
if [[ ! -f "$firma" ]]; then
    keytool -genkeypair -keystore "$firma" -storepass android -keypass android -alias prueba \
        -keyalg RSA -keysize 2048 -validity 10000 -dname "CN=Asistente Celular" 2>/dev/null
fi
"$herramientas/apksigner" sign --ks "$firma" --ks-pass pass:android --key-pass pass:android \
    --v4-signing-enabled false --out "$salida/asistente-celular.apk" "$obra/alineada.apk"
"$herramientas/apksigner" verify "$salida/asistente-celular.apk"
"$herramientas/aapt2" dump badging "$salida/asistente-celular.apk" | head -4
ls -l "$salida/asistente-celular.apk"
