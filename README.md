# Diablo Survivor

Diablo 1 convertido en un juego tipo survivor, hecho sobre [DevilutionX](https://github.com/diasurgical/devilutionX)
(el port de código abierto de Diablo). Corre en **Windows** y **Android** (con controles táctiles y mando).

En el menú principal hay dos modos:

- **Survivor**: el modo nuevo. Usa sus propias partidas guardadas (`survivor_N.sv`) y su propio alijo.
- **Un jugador**: el Diablo clásico de siempre, sin cambios.

El multijugador siempre es clásico.

## Qué necesitas

El juego no incluye los gráficos ni los sonidos de Diablo. Copia el `DIABDAT.MPQ` de tu Diablo original
(por ejemplo, el de GOG):

- **Windows**: junto a `devilutionx.exe`.
- **Android**: abre la app y usa el importador de archivos, o copia el archivo a
  `Android/data/com.moportor.diablosurvivor/files/`.

## Cómo se juega el modo Survivor

- **Historia por pisos**: Catedral → Catacumbas → Cuevas → Infierno, con el pueblo, las tiendas, los objetos,
  las quests y los jefes de Diablo (Carnicero, Rey Esqueleto, Lazarus, Diablo…).
- **Oleadas**: en cada piso los monstruos llegan sin parar desde fuera de tu vista y te persiguen. Cada piso
  es más rápido y pasan más cosas conforme corre el reloj.
- **Brechas**: a los 2:30 de cada piso se abre una brecha (portal rojo) de la que sale un jefe único de pisos
  más profundos. Hasta cerrarla (vencerlo) no puedes bajar por las escaleras. Algunas vienen con **anomalía**
  (Horda, Jefe colosal o Frenesí) y dan una carta extra.
- **Skills automáticas**: se lanzan solas al enemigo más cercano. Cada clase empieza con la suya
  (Guerrero → Torbellino, Pícara → Flechas, Hechicero → Saeta de fuego).
  Skills: Saeta de fuego, Rayo cargado, Relámpago, Ola de llamas, Muro de fuego, Nova, Guardián,
  Espíritu óseo, Flechas y Torbellino (hasta 6 a la vez, nivel 1 a 5).
- **Subir de nivel**: el juego se pausa, eliges **1 de 3 cartas** (skill nueva o mejora) y repartes
  **3 puntos** en las estadísticas survivor. Las estadísticas de Diablo (Fuerza, Magia, Destreza, Vitalidad)
  suben solas según la clase para que sigas pudiendo usar el equipo.
- **Estadísticas survivor**: Poder, Vida, Recarga, Alcance, Proyectiles, Velocidad, Armadura y Suerte.
  Se abren con **V**, tocando el recuadro de arriba a la izquierda, o solas al subir de nivel.
- **Recompensas de brecha** (de Brechas Survivor), eliges 1:
  - **Evolución**: skill al nivel 5 + 3 puntos en su estadística → Bola de fuego, Cadena de rayos, Tempestad,
    Mar de llamas, Cruz ígnea, Apocalipsis, Guardianes, Legión ósea, Lluvia de flechas o Tormenta de acero.
  - **Sinergia**: dos skills de nivel 3 o más esperan menos y cada 4 s atacan juntas
    (Infierno, Tormenta ígnea, Eclipse, Filo espectral…).
  - **Reliquia**: Corazón de brecha, Ojo del vacío, Reloj roto, Cáliz de sangre, Corona del errante, Prisma,
    Ojo de halcón, Ancla y Espejo.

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
