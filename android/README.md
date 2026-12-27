# Asistente Celular

Aplicación para Android que deja que el asistente de voz abra aplicaciones, lea la pantalla y lea
los mensajes sin leer. Pensada para personas ciegas. Es una primera versión: no toca, no escribe y no
envía nada.

La idea viene de [esp32-phone-agent](https://github.com/opc007/esp32-phone-agent) y
[orb-eye](https://github.com/EatTake/orb-eye). El código es propio, porque aquellos aceptan pedidos de
cualquiera que esté en la misma red.

## Instalar

1. En GitHub, **Actions → Compilar asistente →** la última compilación de la rama. Bajar
   `asistente-celular-apk` (la aplicación) y `asistente` (el firmware).
2. Instalar `asistente-celular.apk` en el celular. Hace falta Android 8 o posterior.
3. Abrir **Asistente Celular** y activar los dos permisos. Si Android 13 o posterior no deja, tocar
   "abrir los datos de la aplicación", después los tres puntos de arriba y **Permitir ajustes
   restringidos**.
4. Decirle al asistente **«vincular celular»**, abrir en el navegador del celular la dirección que
   dice y seguir los dos pasos.

Cada compilación tiene otra firma: para instalar una versión nueva hay que desinstalar la anterior,
activar los permisos y vincular de nuevo.

## Seguridad

- La placa crea una clave al azar y se la muestra a un solo celular. Los pedidos y las respuestas van
  cifrados (AES-128-GCM) y cada pedido sirve una sola vez.
- Durante la vinculación la clave viaja sin cifrar por el wifi: conviene hacerlo en la red de casa.
- Los campos de contraseña no se leen. El resto de la pantalla y de los mensajes, incluidos los
  códigos que llegan por SMS, pasa por la inteligencia artificial cuando se pide leerlos.
- Con el celular bloqueado se pueden leer los mensajes, pero no la pantalla ni abrir aplicaciones.
