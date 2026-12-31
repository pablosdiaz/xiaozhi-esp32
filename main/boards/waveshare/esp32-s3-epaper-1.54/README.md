# 产品链接

[微雪电子 ESP32-S3-ePaper-1.54](https://www.waveshare.net/shop/ESP32-S3-ePaper-1.54.htm)

```bash
esptool.py flash_id
V1: 4MB Flash, 2MB PSRAM
V2: 8MB Flash, 8MB PSRAM
```

# 编译配置命令

**克隆工程**

```bash
git clone https://github.com/78/xiaozhi-esp32.git
```

**进入工程**

```bash
cd xiaozhi-esp32
```

**配置编译目标为 ESP32S3**

```bash
idf.py set-target esp32s3
```

**打开 menuconfig**

```bash
idf.py menuconfig
```

**选择板子**

```bash
Xiaozhi Assistant -> Board Type -> Waveshare ESP32-S3-ePaper-1.54_v2
```

**编译**

```bash
python ./scripts/build.py --name esp32-s3-epaper-1.54-v1 waveshare/esp32-s3-epaper-1.54
python ./scripts/build.py --name esp32-s3-epaper-1.54-v2 waveshare/esp32-s3-epaper-1.54
```

**下载并打开串口终端**

```bash
idf.py flash monitor
```


## Reloj y alarma

En reposo la pantalla muestra la hora, la fecha y la próxima alarma. La hora llega del servidor al
encender y se usa la zona horaria fija de `config.json` (`CONFIG_CLOCK_TIMEZONE_OFFSET_MINUTES`,
-180 = Argentina).

La alarma se maneja por voz con `self.alarm.set`, `self.alarm.get`, `self.alarm.snooze` y
`self.alarm.cancel`. Suena hasta 5 minutos y se corta con cualquiera de los dos botones o al
iniciar una conversación. Queda guardada en la memoria, pero el aparato tiene que estar encendido.

## Temperatura y humedad

El sensor SHTC3 de la placa se lee una vez por minuto y se muestra debajo de la fecha. Por voz
responde `self.climate.get`. La placa calienta el sensor: se restan 4 °C, como en el ejemplo de
Waveshare, y se ajusta la humedad. `self.climate.calibrate` corrige esa diferencia con la
temperatura de otro termómetro y la guarda en la memoria.

## Texto en pantalla

La conversación no se transcribe, para que el texto no tape la cara. Solo se muestran los avisos del
sistema, como el código de activación o los errores de red, que ocupan el lugar de la cara.

## Mensajes a Telegram

`self.telegram.send` envía un mensaje dictado a un contacto mediante un bot propio de Telegram.
`self.telegram.setup` ("configurar Telegram") abre durante 10 minutos una página en la red local
para cargar la clave del bot y vincular el contacto, que tiene que abrir el bot una vez.

Lo que ese contacto le escribe al bot se lee en voz alta: al llegar un mensaje se inicia una
conversación y el asistente usa `self.telegram.read`. Durante una
conversación avisa con un sonido y "Hay mensaje" en la primera pausa, y si no se leyó lo lee al
volver al reposo. Si suena la alarma, espera.
Los mensajes de voz se reproducen directamente, y `self.telegram.play_voice` los repite.
Los mensajes de otras personas se ignoran. Los no leídos se pierden si se apaga el aparato.

`self.telegram.send_voice` graba hasta 60 segundos con el micrófono y los manda como mensaje de voz.
Termina con 4 segundos de silencio o con BOOT; el botón de encendido cancela.

La clave del bot es secreta: se guarda solo en la memoria de la placa. **No la pongas en este
repositorio**, que es público, ni en la configuración de compilación.

## Noticias

`self.news.get` lee los 5 primeros títulos de la portada de Infobae o de La Gaceta. Descarga solo el
comienzo de la página y guarda el resultado 10 minutos. Depende de que los diarios sigan marcando
los títulos con `<h2>`; los diarios se cambian en `news_reader.h`.

## Control remoto infrarrojo

Aprende botones de cualquier control infrarrojo (`self.ir.learn`) y los repite (`self.ir.send`).
Guarda la señal tal como llega, así que no depende del protocolo. No sirve para controles por radio
o Bluetooth.

Conexión en el conector J1, numerado según el esquema de Waveshare:

| Módulo | Pin del módulo | Pin de la placa |
| --- | --- | --- |
| Receptor KY-022 | S | GP2 (J1-3) |
| Receptor KY-022 | + (el del medio) | 3V3 (J1-4) |
| Receptor KY-022 | - | GND (J1-6) |
| Emisor KY-005 | S | GP1 (J1-1) |
| Emisor KY-005 | - | GP3 (J1-5), el del LED verde, que hace de masa al enviar; también puede ir a GND |

**El receptor no va a VSYS (J1-2):** puede tener 5 V y dañar la entrada GP2.

## Celular Android

`self.phone.open_app`, `self.phone.read_screen` y `self.phone.read_messages` abren aplicaciones, leen
la pantalla y leen los mensajes sin leer de un celular con la aplicación de la carpeta `android/`.
`self.phone.whatsapp_send` responde o escribe por WhatsApp un mensaje que el usuario dictó, después
de que el asistente lo repite y el usuario confirma. `self.phone.whatsapp_call` llama por WhatsApp a
un contacto y pone el altavoz; `self.phone.call`, lo mismo por la línea a un número dictado o a un
contacto de la agenda.
`self.phone.setup` ("vincular celular") abre durante 10
minutos una página para vincularlo; ver `android/README.md`.

El celular tiene que estar en el mismo wifi o compartir su conexión con la placa. Lo que se lee pasa
por el servicio de inteligencia artificial del asistente.

## Ahorro de batería

Quince segundos después de terminar una conversación la placa apaga el wifi y deja de escuchar la
palabra de activación. **BOOT** la despierta: suena un tono al apretarlo y otro cuando ya se puede
hablar, después de conectarse. Si no encuentra el wifi en 20 segundos, suena un error y vuelve a
descansar. El reloj y la alarma siguen funcionando.

Descansando se conecta cada 5 minutos para ver si llegaron mensajes de Telegram. Con
`self.power.set_saving` ("desactivá el ahorro de batería") vuelve a escuchar siempre. Los tiempos
están en `rest_policy.h`. El procesador no entra en suspensión y no se usa Bluetooth.

## Actualizar por wifi

Diciendo "actualizate" (`self.firmware.update`), la placa busca la última versión publicada en las
versiones (Releases) de este repositorio y, si es más nueva que la suya, la baja por wifi, la
instala y se reinicia. La configuración se conserva. "¿Qué versión tenés?" solo informa.

Cada compilación de la rama `asistente-celular` en GitHub Actions publica `xiaozhi.bin` y
`version.txt` con su número, y se guardan las últimas 5. La placa conoce su número porque el mismo
trabajo lo define al compilar (`ASISTENTE_VERSION` y `ASISTENTE_REPO`); una versión compilada a mano
no se actualiza sola. Si la versión nueva no llega a conectarse con el servidor del asistente, al
reiniciar vuelve la anterior.

No se usa la actualización automática del servidor de XiaoZhi, que instalaría la versión oficial.

## Música de la micro SD

Con canciones MP3 en la tarjeta (formateada en FAT32, en carpetas de hasta 4 niveles), "poné música",
"poné Soda Stereo" o "poné folklore" (`self.music.play`) las busca por carpeta y nombre de archivo y
las pasa una tras otra cuando termina la conversación. "¿Qué música hay?" (`self.music.list`) dice
las carpetas y algunos temas.

La música se corta al apretar un botón, al hablarle al asistente, al sonar la alarma o al llegar un
audio de Telegram. "Seguí con la música" o "pasá a la siguiente" (`self.music.resume`) la retoman.
Se mezclan en aleatorio si se pide cualquier música. Usa el mismo volumen que la voz.

La tarjeta nunca se formatea: si no se puede leer, el asistente lo dice. Se puede poner o cambiar
con la placa prendida; se vuelve a leer al pedir música.
