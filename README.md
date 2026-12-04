# Diablo Survivor

Diablo 1 convertido en un juego tipo survivor, hecho sobre [DevilutionX](https://github.com/diasurgical/devilutionX)
(el port de código abierto de Diablo). Corre en **Windows** y **Android** (con controles táctiles y mando).

En el menú principal hay dos modos:

- **Survivor**: el modo nuevo. Usa sus propias partidas guardadas (`survivor_N.sv`) y su propio alijo.
- **Un jugador**: el Diablo clásico de siempre, sin cambios.

El multijugador siempre es clásico.

## Qué necesitas

El juego no incluye los gráficos ni los sonidos de Diablo. Copia el `DIABDAT.MPQ` de tu Diablo original
(por ejemplo, el de GOG). Para jugar con **Hellfire** (Monje, Bardo, Bárbaro y las zonas de la Colmena y la Cripta)
copia también `hellfire.mpq`, `hfmonk.mpq`, `hfmusic.mpq` y `hfvoice.mpq`; al abrir el juego eliges Hellfire.

- **Windows**: junto a `devilutionx.exe`.
- **Android**: abre la app y usa el importador de archivos, o copia el archivo a
  `Android/data/com.moportor.diablosurvivor/files/`.

## Cómo se juega el modo Survivor

- **Historia por pisos**: Catedral → Catacumbas → Cuevas → Infierno, con el pueblo, las tiendas, los objetos,
  las quests y los jefes de Diablo (Carnicero, Rey Esqueleto, Lazarus, Diablo…).
- **Pisos vacíos y oleadas**: los pisos empiezan sin monstruos sueltos (solo los jefes de la historia). Al llegar
  empieza la **oleada 1 de 3**: los monstruos salen fuera de tu vista y vienen por ti. La barra de arriba a la
  izquierda marca cuántos te faltan; entre oleadas hay una pausa corta.
- **Brecha**: al terminar la oleada 3 se abre un portal rojo y sale un jefe único de pisos más profundos.
  Algunas brechas traen **anomalía** (Horda, Jefe colosal o Frenesí) y dan una carta extra.
- **Invasión**: si a los 90 s el jefe de la brecha sigue vivo, se cura, pega más fuerte y llama refuerzos.
- **Eco del caído**: si tu héroe survivor muere (nivel 3 o más), vuelve como jefe en alguna brecha futura.
  Al vencerlo te deja su skill propia como **Legado**, aunque sea de otra clase.
- **Definitiva**: se carga con 50 muertes y se lanza con **E**, tocando su barra del HUD o con **L3**:
  Furia (Guerrero), Andanada (Pícara), Lluvia arcana (Hechicero), Vendaval (Monje), Cúpula sagrada (Bardo)
  y Terremoto (Bárbaro).
- **Zonas**: al limpiar el piso 4, 8 y 12 se abre el atajo de Tristram a Catacumbas, Cuevas e Infierno.
  Con Hellfire, el piso 8 abre la **Colmena** y el piso 12 la **Cripta** (pisos 17–24, también con oleadas).
- **Flecha de objetivo**: junto a tu personaje una flecha marca a dónde ir: los enemigos lejanos durante la
  oleada, el jefe en la brecha y las **escaleras** cuando el piso queda limpio. En Tristram lleva a la catedral.
- **Skills automáticas**: se lanzan solas al enemigo más cercano. Cada clase empieza con la suya
  (Guerrero → Torbellino, Pícara → Flechas, Hechicero → Saeta de fuego, Monje → Ráfaga de golpes,
  Bardo → Canción de acero, Bárbaro → Hachazo sísmico). Con Hellfire las 6 clases están disponibles en Survivor.
  Skills: Saeta de fuego, Rayo cargado, Relámpago, Ola de llamas, Muro de fuego, Nova, Guardián,
  Espíritu óseo y las propias de cada clase; con Hellfire además Muro de rayos, Inmolación y Elemental
  (hasta 6 a la vez, nivel 1 a 5).
- **Auto apuntado y auto golpe**: si te quedas quieto, tu personaje ataca solo con su arma al enemigo más
  cercano (cuerpo a cuerpo si está pegado, a distancia si llevas arco). Moverte siempre tiene prioridad.
- **Subir de nivel**: el juego se pausa, eliges **1 de 3 cartas** (skill nueva o mejora) y repartes
  **3 puntos** en las estadísticas survivor. Las estadísticas de Diablo (Fuerza, Magia, Destreza, Vitalidad)
  suben solas según la clase para que sigas pudiendo usar el equipo.
- **Estadísticas survivor**: Poder, Vida, Recarga, Alcance, Proyectiles, Velocidad, Armadura y Suerte.
  Se abren con **V**, tocando el recuadro de arriba a la izquierda, o solas al subir de nivel.
- **Recompensas de brecha** (de Brechas Survivor), eliges 1:
  - **Evolución**: skill al nivel 5 + 3 puntos en su estadística → Bola de fuego, Cadena de rayos, Tempestad,
    Mar de llamas, Cruz ígnea, Apocalipsis, Guardianes, Legión ósea, Lluvia de flechas, Tormenta de acero,
    Puños de trueno, Himno de guerra, Terremoto, Cárcel de rayos, Anillo de fuego o Tríada elemental.
  - **Sinergia**: dos skills de nivel 3 o más esperan menos y cada 4 s atacan juntas
    (Infierno, Tormenta ígnea, Eclipse, Filo espectral…).
  - **Reliquia**: Corazón de brecha, Ojo del vacío, Reloj roto, Cáliz de sangre, Corona del errante, Prisma,
    Ojo de halcón, Ancla y Espejo.

### Móvil

- Botones táctiles survivor junto a los de acción: **DEF** (definitiva, con su barra de carga) y **STATS**
  (estadísticas, muestra los puntos pendientes). La lista de skills se acomoda debajo del menú táctil.
- **Editar interfaz** (botón en la ventana de estadísticas, como en Brechas): arrastra con el dedo cualquier pieza
  (cruceta, botones de acción, pociones, menú, DEF, STATS, cuadro del piso y lista de skills); con la barra de arriba
  la agrandas o achicas, cambias su opacidad, la ocultas o la reinicias. Se guarda en `survivor_interfaz.ini`.
- **Actualizaciones** (como en Brechas): al abrir, la app busca la última versión publicada en GitHub. Si solo
  cambiaron datos del juego (balance survivor, tablas de monstruos, objetos, hechizos…), baja **solo esos archivos**
  y se reinicia; si cambió el código, baja la APK completa y Android la instala encima. Si una versión nueva no llega
  al menú, al siguiente inicio vuelve sola a la anterior. También se puede buscar a mano desde la ventana de
  estadísticas (botón *Actualizaciones*). El balance survivor está en `assets/txtdata/survivor/ajustes.tsv`.

### Controles en las ventanas survivor

- **Ratón / táctil**: toca la carta o el `[+]` de la estadística.
- **Teclado**: `1`–`4` eligen carta; flechas y `Enter`; `Esc` o `V` cierra las estadísticas.
- **Mando**: cruceta y `A`; `B` cierra las estadísticas.

## Compilar

Igual que DevilutionX (ver [docs/building.md](docs/building.md)). GitHub Actions compila la APK de Android y el
zip de Windows en cada subida a `main` (pestaña *Actions*, artefactos `DiabloSurvivor-android-apk` y
`DiabloSurvivor-windows-x64`).

El código del modo Survivor está en `Source/survivor/`; el resto del motor solo tiene ganchos pequeños hacia él.

## Créditos y licencia

- Motor: [DevilutionX](https://github.com/diasurgical/devilutionX) de diasurgical, bajo su
  [Sustainable Use License](LICENSE.md) (uso personal y no comercial). Su README original está en
  [docs/README-DevilutionX.md](docs/README-DevilutionX.md).
- Diablo es de Blizzard Entertainment; este proyecto no incluye sus archivos.
- Ideas de brechas, reliquias, sinergias, evoluciones y anomalías: Brechas Survivor.
