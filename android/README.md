# Asistente Celular

Aplicación para Android que deja que el asistente de voz abra aplicaciones, lea la pantalla, lea
los mensajes sin leer, mande por WhatsApp los mensajes que el usuario dicta y haga llamadas, por
WhatsApp o por la línea, en altavoz. Pensada para personas ciegas. Fuera de eso, no toca, no escribe y no envía
nada.

La idea viene de [esp32-phone-agent](https://github.com/opc007/esp32-phone-agent) y
[orb-eye](https://github.com/EatTake/orb-eye). El código es propio, porque aquellos aceptan pedidos de
cualquiera que esté en la misma red.

## Instalar

1. En GitHub, **Actions → Compilar asistente →** la última compilación de la rama. Bajar
   `asistente-celular-apk` (la aplicación) y `asistente` (el firmware).
2. Instalar `asistente-celular.apk` en el celular. Hace falta Android 8 o posterior.
3. Abrir **Asistente Celular** y activar los permisos: el de contactos sirve para escribirle o
   llamar a alguien por WhatsApp, y el de llamadas para llamar por la línea. Si Android 13 o posterior no deja, tocar
   "abrir los datos de la aplicación", después los tres puntos de arriba y **Permitir ajustes
   restringidos**.
4. Decirle al asistente **«vincular celular»**, abrir en el navegador del celular la dirección que
   dice y seguir los dos pasos.

Cada compilación tiene otra firma: para instalar una versión nueva hay que desinstalar la anterior,
activar los permisos y vincular de nuevo.

## WhatsApp

- **Leer:** "leeme los WhatsApp" lee los mensajes sin leer que están en los avisos.
- **Responder o escribir:** "respondele a Laura que llego a las 8" o "mandale un WhatsApp a Juan
  diciendo…". El asistente repite a quién va y el texto, y lo manda solo si el usuario dice que sí.
  - Si hay un aviso de ese chat, lo responde desde el aviso, aun con el celular bloqueado.
  - Si no, busca el contacto entre los que tienen WhatsApp, abre el chat con el texto escrito y
    toca Enviar. Para eso el celular tiene que estar desbloqueado.
  - Solo dice "enviado" si el texto salió del cuadro de escribir.
- **Llamar:** "llamá a Laura por WhatsApp". El asistente confirma a quién llama, empieza una
  llamada de voz y pone el altavoz. El celular tiene que estar desbloqueado y hace falta el permiso
  de contactos.
- Funciona con WhatsApp y WhatsApp Business.

## Llamadas por la línea

"Llamá al 381 661 6983" o "llamá a Laura Albornoz": el asistente repite el número cifra por cifra, o
el nombre, llama por la línea del celular cuando el usuario dice que sí, y pone el altavoz. Si el
contacto tiene varios números, pregunta cuál. Hace falta el permiso de llamadas (y el de contactos
para llamar por el nombre) y el celular desbloqueado. Para números de emergencia, Android puede abrir el teléfono con el número
marcado en vez de llamar: ahí hay que tocar llamar. Si WhatsApp cambia su pantalla, el envío desde el chat
  puede dejar de funcionar; la respuesta desde el aviso no depende de eso.

## Seguridad

- La placa crea una clave al azar y se la muestra a un solo celular. Los pedidos y las respuestas van
  cifrados (AES-128-GCM) y cada pedido sirve una sola vez.
- Durante la vinculación la clave viaja sin cifrar por el wifi: conviene hacerlo en la red de casa.
- Los campos de contraseña no se leen. El resto de la pantalla y de los mensajes, incluidos los
  códigos que llegan por SMS, pasa por la inteligencia artificial cuando se pide leerlos.
- Con el celular bloqueado se pueden leer los mensajes y responder desde el aviso, pero no leer la
  pantalla, abrir aplicaciones ni escribirle a alguien sin aviso.
- La aplicación solo envía si el pedido llega cifrado desde la placa vinculada. Si no llega la
  respuesta del celular, el asistente no repite el envío: pide revisar WhatsApp.
