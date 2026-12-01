# Mi primera canción con FM1-CPC-Tracke

Français : [TUTORIEL-PREMIER-MORCEAU.md](TUTORIEL-PREMIER-MORCEAU.md) · English: [TUTORIAL-FIRST-SONG.md](TUTORIAL-FIRST-SONG.md)

Un taller para descubrir el **M-VAVE FM-1**, entender qué es un **tracker**, crear tus propios sonidos y compone
una canción completa, para después exportarla como **YM6**.

No hace falta que sepas leer partituras ni que conozcas la síntesis de sonido.
Calcula entre una y dos horas para la primera sesión; puedes guardar el trabajo y retomarlo en cada etapa.

Vamos a crear **PETIT VOYAGE**, una canción retro de unos **46 segundos**, con:

- una melodía en el canal **A**;
- un bajo en el canal **B**;
- un bombo y un platillo hi-hat en el canal **C**;
- una introducción, un tema, una variación y un final.

> **Importante: este tutorial es para FM1-CPC-Tracker, no para el firmware original de M-VAVE ni para FM1-TRAX.**
> El paquete del firmware compila y se han comprobado sus presupuestos de memoria, pero aún falta validar su funcionamiento en un
> FM-1 real. La instalación y la vuelta al firmware original se explican en
> [INSTALL.md](../INSTALL.md) (en francés). No instales nada sin haber leído estas precauciones.

## Índice

1. [Primeros pasos](#1-primeros-pasos)
2. [Entender lo que vamos a escribir](#2-entender-lo-que-vamos-a-escribir)
3. [Crear y configurar la canción](#3-crear-y-configurar-la-canción)
4. [Entender los instrumentos y las envolventes](#4-entender-los-instrumentos-y-las-envolventes)
5. [Crear nuestros cuatro instrumentos](#5-crear-nuestros-cuatro-instrumentos)
6. [Escribir el primer compás](#6-escribir-el-primer-compás)
7. [Crear la progresión musical](#7-crear-la-progresión-musical)
8. [Preparar una variación, una introducción y un final](#8-preparar-una-variación-una-introducción-y-un-final)
9. [Ensamblar la canción en el secuenciador](#9-ensamblar-la-canción-en-el-secuenciador)
10. [Escuchar y equilibrar](#10-escuchar-y-equilibrar)
11. [Guardar una copia en la computadora](#11-guardar-una-copia-en-la-computadora)
12. [Exportar a YM6](#12-exportar-a-ym6)
13. [Ir más allá con los arpegios y la envolvente de hardware](#13-ir-más-allá-con-los-arpegios-y-la-envolvente-de-hardware)
14. [Resolver problemas frecuentes](#14-resolver-problemas-frecuentes)

---

## 1. Primeros pasos

### Antes de producir un sonido

1. Baja el potenciómetro **MASTER**, sobre todo antes de conectar unos auriculares.
2. Enciende el FM-1. Si aparece la pantalla de introducción, pulsa cualquier botón para cerrarla.
3. En el primer uso, puede cargarse la canción **NEON CPC**. Pulsa **PLAY** para escucharla y vuelve a pulsa
   **PLAY** para detenerla.
4. Sube el volumen poco a poco.

Los sonidos de chip pueden ser muy agudos: basta con un volumen moderado.

### Botones y encoders

Un **encoder** es una rueda que gira por pasos. En este tutorial:

- **pulsar** significa dar un toque breve;
- **mantener pulsado** significa dejar el botón presionado y luego soltarlo;
- **girar** se refiere a los encoders, no a pulsar su eje.

Según las inscripciones de tu panel, `ALGO` puede aparecer como **ALGORITHM** y `PRESET`, como **PRESETS**.

| Control | Función principal |
|---|---|
| **HOME** | ir a PATTERN; al pulsarlo de nuevo, muestra MIXER |
| **SEQ** | ir a ORDERS; al pulsarlo de nuevo, muestra SONG |
| **EDIT** | abrir el editor del instrumento actual |
| **GLO** | ir a SONGS; al pulsarlo de nuevo, muestra SETUP |
| **PLAY** | iniciar o detener la reproducción |
| **SAVE** | guardar la canción |
| **SELECT**, **ALGO** | desplazarse por las pantallas |
| **K1 a K4** | cambiar los valores indicados en la pantalla actual |
| **PRESET** | elegir el instrumento actual |

**Mira siempre el nombre de la vista antes de actuar.** Por ejemplo, **ENV** escribe un silencio en PATTERN,
pero abre la página PITCH en el editor de instrumentos y crea una posición en ORDERS.

Para volver a una pantalla concreta, pulsa hasta que veas su nombre: no cuentes los toques a ciegas.

### Si no tienes el dispositivo

El emulador del proyecto usa el mismo editor. Desde la raíz del proyecto:

```sh
python3 -m http.server -d web 8000
```

Abre `http://localhost:8000/`. Necesitas el módulo WebAssembly incluido o uno compilado con
`sh host/build_web.sh`. El primer clic cierra la introducción; después, haz clic en **PLAY** para habilita
el sonido e iniciar la música. La parte de USB-MIDI de este tutorial se refiere al dispositivo físico.

## 2. Entender lo que vamos a escribi

### Un tracker no es una grabadora de audio

Un tracker es una lista de instrucciones musicales que avanza **de arriba abajo**:

> «En esta línea, toca esta nota con este instrumento».

No guarda el sonido de tus auriculares. Guarda una receta que el motor de sonido vuelve a reproducir.

En nuestro caso, el chip simulado es un **YM2149 / AY-3-8910**. Ofrece tres canales musicales.
Cada canal solo reproduce una altura tonal a la vez: un evento nuevo puede sustituir al anterior.
Para oír la melodía, el bajo y la percusión al mismo tiempo, usaremos los tres canales.

### Nota, instrumento, patrón, posición y canción

| Término | Explicación sencilla |
|---|---|
| **Nota** | qué tecla del teclado tocar: grave o aguda |
| **Instrumento** | cómo suena esa nota y cómo evoluciona |
| **Celda** | una casilla: un canal y una línea, con nota, instrumento y posibles efectos |
| **Pista** | la columna de celdas de un canal dentro de un patrón |
| **Pattern** | un bloque musical pequeño que contiene los tres canales |
| **Posición** | un paso de la lista de reproducción que señala un patrón |
| **Canción** | los instrumentos, los patrones, sus ajustes y el orden en que se reproducen |

Una posición no contiene necesariamente una copia nueva de la música. Dos posiciones pueden apuntar al
**mismo patrón**: si modificas ese patrón, cambiarán todas sus apariciones.

### Leer las notas

El tracker usa las letras internacionales:

| Pantalla | Nombre en español |
|---|---|
| C | do |
| D | re |
| E | mi |
| F | fa |
| G | sol |
| A | la |
| B | si |

`A-4` significa **la, octava 4**. `A-2` es la misma nota dos octavas más grave.
`C#4` es un do sostenido. El guion de `C-4` no significa «menos cuatro».

Nos limitaremos a las teclas blancas: **la menor**, y después fa mayor, do mayor y sol mayor.

### El tiempo: líneas, ticks y velocidad

Para este ejercicio:

- **TEMPO = 50 Hz**: el reproductor avanza 50 pasos pequeños, llamados *ticks*, por segundo;
- **SPEED = 6**: cada línea dura 6 ticks, es decir, **0,12 segundos**;
- **4 líneas = 1 tiempo**: aquí equivale a **125 pulsos por minuto**;
- **16 líneas = 1 compás de 4 tiempos**, es decir, **1,92 segundos**.

Atención: **TEMPO no es un valor de BPM en este firmware**. Si TEMPO no cambia, aumentar SPEED hace que la canción
vaya más lenta.

### Los números hexadecimales

Las líneas de PATTERN se numeran en base 16:

```text
00 01 02 03 04 05 06 07 08 09 0A 0B 0C 0D 0E 0F
```

Después de `09` vienen `0A`, `0B`, etc. En un patrón de 16 líneas no hay una línea `10`:
`10` en hexadecimal equivale a 16 en decimal.

Nuestros cuatro tiempos empezarán en las líneas **00, 04, 08 y 0C**.
Los números de instrumento y de patrón también aparecen en hexadecimal.

## 3. Crear y configurar la canción

### Empezar con una hoja en blanco

1. Detén la reproducción.
2. Si ya tienes trabajo en curso, pulsa **SAVE** antes de continuar.
3. Abre **SONGS** con **GLO**.
4. Gira **SELECT** hasta una ranura **vacía**. Anota su número: será tu ranura.
5. Pulsa **ENV** para crear una canción nueva. Si la pantalla pide confirmar los cambios sin guardar,
   suelta el botón y vuelve a pulsar **ENV**.
6. Volverás a PATTERN. Las notas estarán vacías; es posible que ya haya instrumentos de fábrica.
7. Pulsa **SAVE** para reservar esta ranura nueva.

> Vamos a reemplazar los instrumentos **01 a 04 solo en esta canción nueva**.
> No hagas estos cambios en tu canción anterior.

### Configurar SONG

Pulsa **SEQ** para mostrar **SONG**, no ORDERS.

- **SELECT** elige una línea de ajuste.
- **K1** cambia su valor.
- En TITLE o AUTHOR, **ALGO** elige el carácter y **K1** cambia la letra.

Configura lo siguiente:

| Ajuste | Valor |
|---|---|
| TITLE | `PETIT VOYAGE` |
| AUTHOR | el nombre que quieras |
| TEMPO | `50 HZ` |
| SPEED | `6` |
| ROWS | `16` |
| PSG CLOCK | `CPC 1MHZ` |
| REF A-4 | `440 HZ` |
| STEREO | `MONO`, para escuchar de forma sencilla por primera vez |
| BEAT | `4` |
| BAR | `16` |
| LOOP TO | `00` |

Reduce ROWS **antes** de introducir las notas. Elegimos 16 líneas para escribir rápidamente los primeros compases;
los patrones del firmware pueden ser más largos.

Pulsa **SAVE**.
## 4. Entender los instrumentos y las envolventes

### Una nota puede cambiar sin volver a tocar una tecla

Imagina que das un golpe a una cuerda:

1. el sonido comienza;
2. suena fuerte;
3. se debilita;
4. desaparece.

Esta evolución del volumen es una **envolvente**. Pertenece al instrumento, no a la melodía.
Por eso, el mismo instrumento puede tocar `A-4` y luego `C-5` con el mismo tipo de ataque y extinción.

### Ataque, caída, sostenido y liberación

Estos términos aparecen a menudo en los sintetizadores:

| Término | Significado |
|---|---|
| **Attack / ataque** | tiempo que tarda el sonido en alcanzar el volumen deseado |
| **Decay / caída** | descenso después del ataque |
| **Sustain / sostenido** | nivel o parte que se repite mientras se mantiene la nota |
| **Release / liberación** | extinción después de que termina la nota |

**Aquí no hay cuatro controles ADSR.** Dibujamos secuencias de valores.
Por ejemplo, una secuencia `15, 12, 9, 6, 3, 0` produce un ataque inmediato y después una caída.
Una secuencia `0, 3, 7, 11, 15` produce un ataque gradual.

El sustain se construye con un **punto de bucle**. No hay una fase de release ADSR automática:
para este taller, los sonidos cortos se apagan gracias a su secuencia de volumen, y `RST` corta un canal.

### Cuatro envolventes de software

| Página | Qué cambia | Ejemplo |
|---|---|---|
| VOL | volumen, de 0 a 15 | sonido punteado o percusión |
| PITCH | periodo del tono | pequeño deslizamiento o vibrato |
| ARP | desplazamiento de nota en semitonos | arpegio o caída de altura |
| NOISE | periodo del ruido, de 1 a 31; 0 desactiva el ruido | soplido, platillo hi-hat, caja |

Un **semitono** es la distancia entre dos teclas contiguas, incluidas las negras.
`+12` semitonos equivale a una octava más aguda; `-12`, a una octava más grave.

El pitch de la página PITCH es un desplazamiento de **periodo**, no un valor en semitonos:
un periodo mayor produce un sonido más grave.

### Longitud, bucle y velocidad

En las cuatro páginas de secuencias:

| Encoder | Acción |
|---|---|
| SELECT | elegir el paso que se va a modificar |
| K1 | cambiar el valor de ese paso |
| K2 | ajustar el número de pasos, o longitud |
| K3 | elegir el paso de bucle o dejarlo sin bucle |
| K4 | ajustar la velocidad |

Los pasos empiezan en **0**. Una longitud de 4 incluye los pasos 0, 1, 2 y 3.

La duración de un paso es **velocidad + 1 ticks**:

- velocidad 0: 20 ms a 50 Hz;
- velocidad 1: 40 ms;
- velocidad 2: 60 ms.

Así, una envolvente de volumen de 8 pasos a velocidad 2 dura **480 ms**, sin bucle.
No confundas esta velocidad local con **SPEED = 6**, que ajusta las líneas de la canción.

Sin bucle, el final de la envolvente **VOL termina el sonido**. En las otras páginas, el último valor permanece
activo si no se define un bucle. Una longitud VOL de **0 no es silencio**: produce un volumen constante de 15.

## 5. Crear nuestros cuatro instrumentos

Vamos a modificar cuatro números:

| Número | Nombre propuesto | Función |
|---|---|---|
| 01 | `PLUCK` | melodía punteada |
| 02 | `BAJO` | notas graves |
| 03 | `KICK` | bombo electrónico |
| 04 | `HAT` | platillo hi-hat de ruido |

### Preparar un instrumento vacío

Repite esta preparación **para cada uno de los cuatro instrumentos** antes de aplicar su receta:

1. Pulsa **EDIT** para abrir INSTRUMENT.
2. Elige su número con **PRESET**.
3. Mantén pulsado **FX** durante aproximadamente un segundo y suéltalo. La pantalla pregunta `CLEAR INSTRUMENT?`.
4. Mantén pulsado **FX** una segunda vez durante un segundo y suéltalo: el instrumento se restablece (`CLEARED`).
5. Pulsa brevemente **EDIT** para volver a la página **VOL**.

Al borrar se eliminan las envolventes anteriores y se desactiva la envolvente de hardware. Queda un instrumento
con un tono sencillo, `SOFT`. Un instrumento vacío puede sonar de forma continua mientras su longitud VOL sea 0:
no es un fallo.

Para ponerle nombre al instrumento:

1. mantén pulsado **SAVE** durante aproximadamente un segundo y suéltalo;
2. **SELECT** elige la posición del carácter y **K1** cambia la letra;
3. vuelve a mantener pulsado **SAVE** y suéltalo para terminar el nombre.

Una pulsación **breve** de SAVE guarda la canción; una pulsación **larga** en INSTRUMENT permite editar el nombre.

### Instrumento 01: PLUCK, una melodía punteada

En la página VOL:

1. Con **K2**, ajusta la longitud a **8**.
2. Con **K3**, baja hasta dejarlo **sin bucle**.
3. Con **K4**, ajusta la velocidad a **2**.
4. Con SELECT y K1, introduce lo siguiente:

| Paso | 0 | 1 | 2 | 3 | 4 | 5 | 6 | 7 |
|---|---|---|---|---|---|---|---|---|
| Volumen | 15 | 13 | 11 | 9 | 7 | 5 | 3 | 0 |

Deja PITCH, ARP y NOISE con una longitud de **0**. La envolvente de hardware sigue desactivada.

Toca una tecla y escucha. El sonido debe empezar con fuerza y después decaer, aunque mantengas la tecla
presionada. Vuelve a tocar la tecla para reiniciar la envolvente.

**Prueba:** cambia la velocidad VOL a 0, escucha el sonido punteado más corto y vuelve a **2**.
Acabas de cambiar la duración del *decaimiento* sin cambiar las notas de la melodía.

### Instrumento 02: BAJO

Prepara el número 02 como se explicó antes y ajusta VOL:

- longitud **8**;
- sin bucle;
- velocidad **1**;
- valores **12, 12, 11, 10, 8, 6, 3, 0**.

Deja vacías las otras tres envolventes y desactiva la envolvente de hardware.
Este sonido dura unos 320 ms. Dejará un pequeño espacio antes del siguiente tiempo.

Para escucharlo en el registro grave, usa OCT-/OCT+ si hace falta; más adelante introduciremos directamente
las notas `A-2`, `F-2`, etc. con el encoder.

### Instrumento 03: KICK

El bombo electrónico combina una caída de volumen con una **caída rápida de altura**.

Prepara el número 03 y configura lo siguiente:

| Página | Longitud | Bucle | Velocidad | Valores, en orden |
|---|---|---|---|---|
| VOL, botón EDIT | 6 | ninguno | 0 | 15, 12, 8, 5, 2, 0 |
| ARP, botón LFO | 6 | ninguno | 0 | 12, 7, 0, -5, -12, -12 |

En ARP, comprueba que la fuente muestra **OWN**: estamos modificando la envolvente del propio instrumento,
no una tabla compartida. Después de borrarlo, OWN es la fuente esperada.

Al pulsar LFO se abre ARP; **si vuelves a pulsarlo con esta página abierta, cambia la fuente**.
Si cambiaste la fuente por error, mantén pulsado LFO, gira SELECT hasta la fuente 0 y suéltalo.

Deja PITCH y NOISE vacíos, el enlace en SOFT y la envolvente de hardware desactivada.
Tocaremos este sonido en `C-3`: empezará una octava más agudo y después caerá hacia el registro grave.
Sonará como un pequeño «piu-bum» de consola, más que como un bombo acústico.

### Instrumento 04: HAT

El platillo hi-hat no necesita una altura tonal precisa: usaremos el **generador de ruido**.

Prepara el número 04 y configura lo siguiente:

| Página | Longitud | Bucle | Velocidad | Valores, en orden |
|---|---|---|---|---|
| VOL, botón EDIT | 4 | ninguno | 0 | 9, 6, 3, 0 |
| NOISE, botón FX breve | 4 | ninguno | 0 | 2, 3, 4, 0 |

Después, abre la página **HW ENV** con **ARP**:

1. **SELECT** elige la línea **LINK**.
2. Gira **K1** hasta **NOSOFT**.
3. Comprueba que **HARDWARE ENV** esté desactivada.

Aquí NOSOFT significa «sin tono». Los valores de NOISE distintos de cero abren el ruido:
por eso queda un pequeño soplido percusivo, no una nota silbada.

El ruido se comparte entre los tres canales del YM2149. En este ejercicio, solo lo utiliza HAT.

**Punto de control:** ya tienes cuatro sonidos distintos. Pulsa brevemente **SAVE** para conservarlos
en la canción. No hace falta guardarlos por separado en la biblioteca para que queden guardados.

## 6. Escribir el primer compás

### Introducir las notas despacio y sin tocar el teclado

Muestra **PATTERN** con HOME y detén la reproducción.
Usaremos los encoders, así no tendrás que localizar las octavas con el teclado.

Para cada evento:

1. **SELECT** elige la línea.
2. **ALGO** elige el canal A, B o C.
3. **PRESET** elige el instrumento actual.
4. **K1** coloca o cambia la nota; gira hasta que aparezca la indicada.
5. **K2** ajusta explícitamente el número de instrumento de esa celda.

En una celda vacía, el primer movimiento de K1 recupera la última nota usada: sigue girando mientras lees
la pantalla. **K1 y K2 editan las celdas aunque REC esté desactivado.**

Para este taller, deja **REC desactivado** y no toques K3/K4: sirven para los efectos.
El modo REC también permite introducir notas con el teclado, pero aquí no hace falta.

### Patrón 00: la meno

Al principio, la posición 00 usa el patrón 00. Introduce exactamente los eventos siguientes.
Todas las demás celdas deben quedar **vacías**.

| Línea | Canal A: melodía | Instrumento | Canal B: bajo | Instrumento | Canal C: percusión | Instrumento |
|---|---|---|---|---|---|---|
| 00 | A-4 | 01 | A-2 | 02 | C-3 | 03 |
| 02 | — | — | — | — | C-3 | 04 |
| 04 | C-5 | 01 | A-2 | 02 | — | — |
| 06 | — | — | — | — | C-3 | 04 |
| 08 | E-5 | 01 | E-2 | 02 | C-3 | 03 |
| 0A | — | — | — | — | C-3 | 04 |
| 0C | C-5 | 01 | A-2 | 02 | — | — |
| 0E | — | — | — | — | C-3 | 04 |

En nuestras tablas, **— significa «no introduzcas nada»**, no una nota.

Las celdas vacías no detienen automáticamente el sonido anterior: su envolvente continúa.
El bombo y el platillo hi-hat comparten el canal C porque no empiezan en las mismas líneas.

### Primera escucha

1. Mantén pulsado PLAY durante aproximadamente un segundo para empezar desde el principio.
2. Escucha varias repeticiones del compás.
3. Pulsa PLAY para detener la reproducción.

Deberías oír «melodía + bajo + un pequeño ritmo». Por ahora solo hay una posición:
se repite, y eso es normal.

### Corregir un erro

- Nota equivocada: coloca el cursor sobre ella y cambia **K1**.
- Instrumento equivocado: cambia **K2**, no solo PRESET.
- Para borrar una sola celda sin ambigüedad: marca **esa celda** manteniendo pulsado SEL y girando
  SELECT una línea; luego vuelve a la línea inicial **antes de soltar SEL**. Después pulsa
  ENV: `BLOCK CLEARED` borra la selección.
- Para cortar una nota, pulsa ENV sin una selección y se escribirá `RST`. El cursor puede avanzar según
  el ajuste EDIT STEP: vuelve a colocarlo si hace falta.
- En PATTERN, **ARP** deshace la última edición disponible; al pulsarlo de nuevo, la rehace.
  No es un guardado ni un historial ilimitado.

Pulsa SAVE.
## 7. Crear la progresión musical

Una secuencia de cuatro compases basta para dar dirección a la música:

```text
la menor → fa mayor → do mayor → sol mayo
   Am          F           C           G
```

Vamos a copiar el primer compás, conservar su ritmo y después cambiar las notas.

### Duplicar sin modificar el original

1. Muestra **ORDERS** con SEQ.
2. Con SELECT, colócate en la posición 00.
3. Pulsa **LFO brevemente** y suéltalo.
4. El mensaje `DUPLICATED / OWN TRACKS` indica que se ha creado una posición nueva y una copia independiente
   del patrón. En nuestra canción nueva, esta copia es el **patrón 01**.
5. Pulsa **SEL** para abrir este nuevo compás en PATTERN.

**No mantengas LFO pulsado: una pulsación larga elimina una posición.**

Cambia únicamente las notas de los canales A y B en las cuatro líneas siguientes. Conserva los instrumentos
01 y 02 y **no cambies el canal C**.

| Patrón | Acorde | A, línea 00 | A, línea 04 | A, línea 08 | A, línea 0C | B, línea 00 | B, línea 04 | B, línea 08 | B, línea 0C |
|---|---|---|---|---|---|---|---|---|---|
| 00, ya hecho | Am | A-4 | C-5 | E-5 | C-5 | A-2 | A-2 | E-2 | A-2 |
| 01 | F | A-4 | C-5 | F-5 | C-5 | F-2 | F-2 | C-3 | F-2 |
| 02 | C | G-4 | C-5 | E-5 | C-5 | C-3 | C-3 | G-2 | C-3 |
| 03 | G | G-4 | B-4 | D-5 | B-4 | G-2 | G-2 | D-3 | G-2 |

Para crear **02**, vuelve a ORDERS, selecciona la última posición, duplícala con una pulsación breve de LFO
y ábrela con SEL. Haz lo mismo para **03**.

A estas alturas, ORDERS debe contener cuatro posiciones que usen, respectivamente, **00, 01, 02 y 03**.
Inicia la reproducción desde la posición 00: ya tienes tu primer tema de cuatro compases.

> No transpongas sin más todo el compás de la menor a fa: obtendrías fa **menor**.
> Las notas anteriores también cambian el color del acorde.

## 8. Preparar una variación, una introducción y un final

Vamos a crear otros tres patrones. Para controlar su número, sigue este método:

1. Muestra ORDERS.
2. Con SELECT, vuelve a la **posición 00**, que usa el patrón 00.
3. Duplica con **LFO breve**: el siguiente patrón libre se convierte en una copia del 00, insertada justo después
   de esa posición. Las demás posiciones se desplazan, pero conservan sus patrones.
4. Abre la posición nueva con SEL y modifícala.

Para cada copia nueva, vuelve a la **posición 00**, no a la última copia creada.
Conserva al menos una posición que haga referencia a cada patrón preparado: un patrón sin referencias puede
reutilizarse como espacio libre al crear otro más adelante.
En el siguiente paso reorganizaremos toda la lista ORDERS.

### Patrón 04: una respuesta melódica

Crea la copia 04 y cambia solo la melodía:

| Línea | A, instrumento 01 |
|---|---|
| 00 | E-5 |
| 04 | G-5 |
| 08 | E-5 |
| 0C | A-5 |

El bajo y la percusión siguen igual que en 00.

### Patrón 05: la introducción

Crea otra copia del 00, que debe ser el patrón **05**.
Borra toda su pista A:

1. En PATTERN, selecciona el canal A, línea 00.
2. Mantén pulsado SEL y gira SELECT hasta la línea **0F**.
3. Suelta SEL y pulsa **ENV**.
4. `BLOCK CLEARED` confirma que se ha borrado.

La introducción ya solo contiene bajo y percusión.
Como es una copia independiente, la melodía del 00 permanece intacta.

### Patrón 06: el final

Crea otra copia del 00, que debe ser el patrón **06**.
Borra sus tres pistas y luego introduce la tabla siguiente.

Para borrar las tres pistas de una vez: empieza en A/00, mantén pulsado SEL, ve con SELECT a 0F
y con ALGO a C, suelta SEL y pulsa ENV.

| Línea | A | Instrumento | B | Instrumento | C | Instrumento |
|---|---|---|---|---|---|---|
| 00 | A-4 | 01 | A-2 | 02 | C-3 | 03 |
| 04 | E-5 | 01 | — | — | — | — |
| 08 | A-4 | 01 | A-2 | 02 | — | — |

Las últimas líneas quedan vacías. Las envolventes sin bucle terminan por sí solas:
se resuelve en la y después queda un breve silencio.

Pulsa SAVE. Ya existen los patrones **00 a 06**, aunque la lista de posiciones aún sea provisional.

## 9. Ensamblar la canción en el secuenciado

### Para qué sirve ORDERS

ORDERS es nuestra lista de reproducción. Reutilizar un patrón no crea otra copia de sus notas.
Para nuestro arreglo necesitamos **24 posiciones**.

En ORDERS:

- SELECT elige la posición;
- K2 elige el patrón que reproduce esa posición;
- un paso positivo de K3 añade una posición al final de la lista;
- un paso negativo de K3 elimina la última posición;
- K4 ajusta el punto de bucle.

Gira K3 **despacio, un paso cada vez**, hasta tener 24 posiciones, numeradas de **00 a 17**
en pantalla. `17` en hexadecimal equivale a 23: al contar la posición 00, son 24 en total.

Para cada posición, ajusta PAT con K2 siguiendo esta ruta:

| Parte | Posiciones que aparecen en pantalla | Patrones, en orden |
|---|---|---|
| Introducción | 00, 01 | 05, 05 |
| Tema, primera vuelta | 02, 03, 04, 05 | 00, 01, 02, 03 |
| Tema, segunda vuelta | 06, 07, 08, 09 | 00, 01, 02, 03 |
| Variación, primera vuelta | 0A, 0B, 0C, 0D | 04, 01, 02, 03 |
| Variación, segunda vuelta | 0E, 0F, 10, 11 | 04, 01, 02, 03 |
| Vuelve el tema | 12, 13, 14, 15 | 00, 01, 02, 03 |
| Final | 16, 17 | 06, 06 |

Comprueba también lo siguiente:

- **HGT = 16** en todas las posiciones;
- las transposiciones **TA, TB, TC = +00**;
- el punto de bucle **L** está en la posición **00**.

No modifiques las columnas TRACKS: permiten compartir pistas de forma avanzada, algo que aquí no necesitamos.

### Escuchar la estructura completa

En ORDERS, elige la posición **00** y mantén pulsado PLAY durante aproximadamente un segundo.
Una pulsación breve empieza desde la posición seleccionada; mantenerlo pulsado alrededor de un segundo fuerza el inicio
desde el principio de la canción.

La canción dura:

```text
24 posiciones × 16 líneas × 6 ticks ÷ 50 Hz = 46,08 segundos
```

Después del final, el reproductor vuelve al punto de bucle 00. **No se detiene automáticamente.**
El final es musical; el bucle es un ajuste de reproducción. Pulsa PLAY para detenerla.

**Punto de control:** deberías reconocer una entrada rítmica, el tema, una respuesta más aguda,
el regreso del tema y un final más sencillo.
## 10. Escuchar y equilibra

HOME permite mostrar **MIXER**: los niveles y los osciloscopios muestran los tres canales.

- Allí, K1, K2 y K3 activan o desactivan A, B y C, respectivamente.
- En PATTERN, una pulsación breve de LFO silencia o reactiva el canal del cursor; una pulsación larga lo deja en solo.
- Estos controles sirven para **escuchar cada canal por separado**, no para escribir una introducción o un final.

Antes de la escucha final, vuelve a activar los tres canales.
Nuestro arreglo está escrito en los patrones, no en los controles de silencio.

Si la melodía lo tapa todo:

1. detén la reproducción;
2. abre el instrumento 01;
3. baja un poco sus valores VOL, por ejemplo, `13, 11, 9, 7, 5, 3, 1, 0`;
4. vuelve a escuchar.

Modificar el instrumento 01 cambia **todas las notas que lo usan**, en todos los patrones.
Es muy práctico para mezclar toda una canción, pero no es un cambio local.

También es posible cambiar el volumen de una sola nota con un efecto:

1. en PATTERN, colócate sobre la nota;
2. con FX breve, elige una de las cuatro ranuras de efecto libres;
3. K3 elige el tipo **v**;
4. K4 ajusta, por ejemplo, el valor hexadecimal **C**, es decir, 12 de 15.

El campo puede mostrar `v00C`. **v000 corta el volumen**, no significa «sin efecto».
Este volumen del canal puede mantenerse: vuelve a poner **v00F** donde quieras recuperar el máximo.
Este ejercicio es opcional; la canción principal funciona sin efectos.

## 11. Guardar una copia en la computadora

### No confundas los tres tipos de archivo

| Formato | Contenido | ¿Para qué sirve? |
|---|---|---|
| **FM1C**, extensión `.fm1c` | tu proyecto editable: notas, instrumentos y arreglo | continuar trabajando en FM1-CPC-Tracker |
| **YM6**, extensión `.ym` | los comandos del chip, fotograma a fotograma | escuchar o reutilizar el flujo de sonido |
| **AKS**, extensión `.aks` | un proyecto de Arkos Tracker obtenido mediante conversión | intentar seguir editándolo en AT3 |

Un archivo YM6 **no sustituye la copia de seguridad del proyecto**: no conserva tus patrones en formato editable.

1. Detén la reproducción.
2. Pulsa SAVE.
3. En SONGS, comprueba el título y la ranura elegida.

### Crear una copia FM1C mediante USB-MIDI

Conecta un cable USB de datos. Cierra las aplicaciones que usen el puerto MIDI del FM-1
(DAW, aplicación de M-VAVE o página web con MIDI).

Los comandos siguientes se ejecutan en un terminal abierto **en la raíz del proyecto**.
Para USB-MIDI, es preferible usar **Python directamente en Windows**; WSL no detecta automáticamente
los puertos USB-MIDI de Windows. Si usas Python en Linux o macOS, sustituye `py` por `python3`.

```powershell
py -m pip install mido python-rtmidi
py tools\fm1cpc_link.py info
py tools\fm1cpc_link.py list
py tools\fm1cpc_link.py get mem petit_voyage.fm1c
```

`mem` lee la canción que está actualmente en la memoria. Para leer una ranura guardada, sustituye `mem`
por su número **decimal**, tal como se muestra con `list`:

```powershell
py tools\fm1cpc_link.py get 3 petit_voyage_slot3.fm1c
```

Este `3` es solo un ejemplo: usa tu propia ranura.
Si hay varios dispositivos conectados, `--port` va **antes** del comando:

```powershell
py tools\fm1cpc_link.py --port "FM-1" info
```

Guarda varias copias de tu proyecto, con fechas distintas.
Para volver a cargar un archivo, primero guarda la canción que tengas abierta:

```powershell
py tools\fm1cpc_link.py put petit_voyage.fm1c mem
```

**Atención: este comando sustituye la canción que está en la memoria.** Después tendrás que pulsar SAVE
para conservarla en una ranura del FM-1.

> El cliente USB-MIDI se ha probado con el código de enlace del firmware en el simulador,
> pero todavía no en un FM-1 real.

## 12. Exportar a YM6

### Método sencillo: solicitar el archivo desde el ordenado

Detén la reproducción y ejecuta:

```powershell
py tools\fm1cpc_link.py export petit_voyage.ym
```

La herramienta:

1. pide al FM-1 que reproduzca la canción **virtualmente**;
2. espera a que se genere el YM6;
3. lee el archivo por USB-MIDI y comprueba cada bloque;
4. escribe `petit_voyage.ym` en la carpeta actual;
5. borra de la memoria flash el objeto de exportación temporal.

Esto **no borra la canción ni su copia guardada**. La opción `--keep`, que se escribe después del nombre del archivo,
solo conserva en el dispositivo la copia temporal del YM6.

El renderizado virtual no es una grabación de los auriculares: no tienes que reproducir la canción en tiempo real,
y el potenciómetro MASTER no ajusta el volumen del archivo.

### Entender el comando del dispositivo

También puedes abrir **SONG**, bajar hasta **EXPORT YM6** y pulsar **SEL**.
Al cabo de unos segundos, `YM6 READY` indica que se ha creado un YM6 en la memoria flash.

El FM-1 no aparece como un disco USB ni tiene aquí un sistema de archivos de usuario:
para obtener el archivo en la computadora siempre hay que transferirlo con el cliente.
El comando `export` anterior basta por sí solo; no hace falta usar los dos métodos seguidos.

### Comprobar y escuchar el resultado

Desde el mismo terminal:

```powershell
py tools\ym6tool.py info petit_voyage.ym
py tools\ym6tool.py validate --strict petit_voyage.ym
py tools\ym6tool.py wav petit_voyage.ym petit_voyage.wav
```

Después, abre el WAV en tu reproductor de audio.
El renderizado WAV de esta herramienta es sencillo y mono: sirve para comprobar la música, no para reproducir exactamente
la salida analógica del FM-1.

Si no haces los ejercicios opcionales que cambiarían la duración, deberías obtener:

- **2 304 fotogramas**;
- una frecuencia de reproducción de **50 Hz**;
- un reloj PSG de **1 000 000 Hz**;
- una duración de **46,08 segundos**;
- un punto de bucle en el **fotograma 0**.

Un reproductor YM puede seguir este punto y repetir la música indefinidamente. El archivo contiene una reproducción
completa de nuestro arreglo; el reproductor decide si la repite.

### Exportar desde el proyecto, sin FM-1

Si ya has obtenido `petit_voyage.fm1c`, puedes usar el mismo exportador en la computadora.
En WSL/Linux, desde la raíz del proyecto:

```sh
sh host/build_tool.sh
build/host/fm1cpc_tool ym petit_voyage.fm1c petit_voyage.ym
python3 tools/ym6tool.py validate --strict petit_voyage.ym
```

Este método no necesita acceso a USB-MIDI desde WSL.

### ¿Y Arkos Tracker 3?

**AT3 no importa un YM6 como una canción editable.** Su Streamed Music Analyzer sirve para analizar un flujo
y extraer instrumentos, no para reconstruir nuestros patrones automáticamente.

Para intentar recuperar un proyecto editable, usa la copia FM1C:

```powershell
py tools\fm1c2aks.py petit_voyage.fm1c petit_voyage.aks
```

El conversor es **experimental**: aún falta validar que el resultado se abra en AT3.
Lee las advertencias de conversión; nunca tires el FM1C original.
Consulta [AT3-MAPPING.md](AT3-MAPPING.md) (en francés) para conocer los límites en detalle.
## 13. Ir más allá con los arpegios y la envolvente de hardware

Estos experimentos son opcionales. Primero guarda una copia de seguridad del proyecto terminado y luego trabaja en
una copia para no modificar la versión de referencia.

### Un arpegio: sugerir un acorde con un solo canal

Normalmente, un acorde toca varias notas a la vez. Un **arpegio** las toca una detrás de otra.
Eso produce enseguida el sonido de acorde «chispeante» de los ordenadores de 8 bits.

En una copia de PLUCK, en la página ARP y con la fuente OWN:

- longitud: **3**;
- valores: **0, 3, 7**;
- bucle: **paso 0**;
- velocidad: **0**.

Toca `A-4`: los desplazamientos dan **A, C, E**, es decir, la menor.
Para un acorde mayor, la fórmula sería **0, 4, 7**.

No es una transposición universal: si reutilizas este instrumento para un fa que debería ser mayor,
`0, 3, 7` produciría fa menor. Usa instrumentos distintos o tablas adaptadas a cada acorde.

### Un sonido sostenido con un bucle de volumen

En una copia de un instrumento, prueba estos valores de VOL:

- longitud **4**;
- valores **15, 12, 9, 7**;
- velocidad **2**;
- bucle en el **paso 3**.

El sonido baja y luego repite el valor 7. Ya no se apaga por sí solo al cabo de cuatro pasos.
En el patrón, coloca un `RST` en la línea donde quieras que se detenga.

Has creado un **sostenido**, pero no una fase de release automática.

### La envolvente de hardware: otro tipo de sonido

El reproductor calcula las envolventes anteriores. El chip también tiene **un generador de envolvente
de hardware**, capaz de repetir muy deprisa una forma de volumen y producir un timbre zumbante.

En una copia de un instrumento:

1. abre HW ENV con ARP;
2. ajusta LINK a **SOFT→HARD**; la envolvente de hardware se activa;
3. ajusta RATIO a **0** para empezar;
4. elige SHAPE R13 **8**, una caída repetida;
5. activa RETRIGGER para reiniciar la forma con cada nota;
6. toca unas notas y compáralas con SHAPE **10**, una forma triangular.

Con SOFT→HARD, el periodo de hardware se deduce del periodo del tono:
por eso, el campo PERIOD no es el ajuste que necesitamos en este experimento.
RATIO cambia la relación entre ambos y transforma mucho el timbre.

El YM2149 solo tiene **una envolvente de hardware compartida entre los tres canales**.
Para empezar, asígnala a un solo instrumento tocado en un solo canal.
La envolvente de software VOL sin bucle sigue determinando cuándo termina el instrumento.

## 14. Resolver problemas frecuentes

| Problema | Qué comprobar |
|---|---|
| No hay sonido | MASTER, conexión, reproducción, canal silenciado o en solo, volumen del instrumento |
| El primer clic en la web no inicia nada | cierra la introducción y luego haz clic en PLAY para activar el sonido |
| El sonido no se detiene nunca | ¿VOL tiene longitud 0 o un punto de bucle? Añade un final o un RST |
| El platillo hi-hat toca una nota | LINK debe estar en NOSOFT y NOISE debe tener valores distintos de cero |
| La melodía toca el bajo | comprueba con K2 el número de instrumento en las celdas; PRESET por sí solo no lo corrige |
| Un cambio modifica varios pasajes | varias posiciones usan el mismo patrón o varias notas usan el mismo instrumento |
| Las notas cambian en otro patrón | comprueba si se comparten pistas; es preferible duplicar en ORDERS con LFO breve |
| El cursor avanza después de ENV | se debe a EDIT STEP; vuelve a colocarlo o usa una selección de bloque para borrar |
| La música va demasiado lenta | TEMPO está en Hz; un SPEED alto significa más ticks por línea |
| La canción vuelve a empezar al terminar | es el punto LOOP TO; detén la reproducción con PLAY |
| `NO ROOM` | guarda una copia en la computadora antes de liberar las ranuras que no necesites |
| `PLAYER BUSY` | detén la reproducción, espera y vuelve a iniciar la exportación |
| Python no detecta ningún FM-1 | usa Python de Windows para los puertos de Windows, un cable de datos, cierra otros programas MIDI y comprueba `--port` |
| AT3 no permite editar el YM | usa el proyecto FM1C y el conversor AKS experimental |

### Tu lista de comprobación

- [ ] Sé distinguir una nota, un instrumento, un patrón y una posición.
- [ ] He creado un sonido punteado, un bajo y dos percusiones.
- [ ] Sé cambiar un decaimiento con los pasos de volumen y su velocidad.
- [ ] He escrito cuatro compases y una variación.
- [ ] He creado una introducción, un tema y un final en ORDERS.
- [ ] He guardado la canción en una ranura del FM-1.
- [ ] Tengo una copia editable `petit_voyage.fm1c` en la computadora.
- [ ] He generado, validado y escuchado `petit_voyage.ym`.

**¡Enhorabuena: has compuesto una canción completa de tres canales!**
Para tu siguiente canción, cambia primero una sola cosa: la melodía, el ritmo o el timbre.
Así podrás oír mejor qué aporta cada decisión.

Para consultar todos los controles: [guía del usuario](GUIDE-UTILISATEUR.md) (en francés).
Para entender el motor: [guía del desarrollador](GUIDE-DEVELOPPEUR.md) (en francés).