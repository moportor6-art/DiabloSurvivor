/**
 * @file survivor/interfaz.hpp
 *
 * Editor de interfaz (como el de Brechas Survivor): cada pieza de los controles táctiles y del HUD survivor
 * se puede mover, agrandar, achicar, transparentar u ocultar. Se guarda en survivor_interfaz.ini.
 */
#pragma once

#include <cstdint>

#include "engine/circle.hpp"
#include "engine/point.hpp"
#include "engine/rectangle.hpp"
#include "engine/surface.hpp"

namespace devilution {

enum class PiezaUI : uint8_t {
	Cruceta,
	Quieto,
	Primario,
	Secundario,
	Hechizo,
	Cancelar,
	PocionVida,
	PocionMana,
	Menu,
	Definitiva,
	Estadisticas,
	Hud,
	Skills,
	Num,
};

/** Toma las posiciones de fábrica de los controles táctiles y aplica las guardadas. Tras InitializeVirtualGamepad. */
void InterfazTomarBase();

/** Opacidad de la pieza (255 = sólida, 0 = oculta). */
uint8_t InterfazAlfa(PiezaUI pieza);
bool InterfazOculta(PiezaUI pieza);
/** Desplazamiento elegido por el jugador para las piezas del HUD survivor. */
Displacement InterfazDesplazamiento(PiezaUI pieza);
/** Botones táctiles survivor (definitiva y estadísticas) ya movidos y escalados. */
Circle InterfazBoton(PiezaUI pieza);
/** Las piezas del HUD survivor avisan cada cuadro dónde se dibujaron (para tocarlas en el editor). */
void InterfazRegistrarRect(PiezaUI pieza, Rectangle rect);

bool EditorActivo();
void EditorAbrir();
void EditorCerrar();
/** tipo: 0 = tocar/presionar, 1 = arrastrar, 2 = soltar. Devuelve true si el editor usó el evento. */
bool EditorPuntero(int tipo, Point punto);
void EditorDibujar(const Surface &out);

} // namespace devilution
