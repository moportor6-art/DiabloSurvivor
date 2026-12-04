/**
 * @file survivor/survivor.hpp
 *
 * Modo Survivor de Diablo Survivor: oleadas, skills automáticas, estadísticas survivor,
 * brechas con jefes, reliquias, evoluciones y sinergias (ideas traídas de Brechas Survivor).
 * El modo clásico de Diablo no pasa por nada de esto (SurvivorActivo() es falso).
 */
#pragma once

#include <cstddef>
#include <cstdint>
#include <expected>
#include <memory>
#include <string>
#include <string_view>

#include "controls/controller_buttons.h"
#include "engine/point.hpp"
#include "engine/surface.hpp"

namespace devilution {

struct Player;
struct Monster;

/** Se elige en el menú principal: "Survivor" lo activa, "Un jugador" (clásico) lo apaga. */
extern bool SurvivorModoElegido;

/** Verdadero solo en una partida de un jugador en modo Survivor. */
bool SurvivorActivo();

// ── Partida y guardado ──
void SurvivorNuevoHeroe();
void SurvivorNuevaPartida();
std::string SurvivorSerializar();
void SurvivorDeserializar(const std::byte *datos, size_t largo);

// ── Ganchos del motor ──
void SurvivorTick();
std::expected<void, std::string> SurvivorTiposDeNivel();
void SurvivorAlEntrarNivel();
void SurvivorAlSubirNivel(Player &player);
void SurvivorAlMorirMonstruo(Monster &monster, bool sendmsg);
bool SurvivorPermiteBotin(const Monster &monster);
bool SurvivorPuedeBajar();
/** En Survivor los pisos empiezan vacíos: los monstruos llegan por oleadas. */
bool SurvivorSinMonstruosIniciales();
/** Lanza la definitiva de la clase si está cargada (E, botón del HUD o L3). */
bool SurvivorDefinitiva();
/** Valor de balance de txtdata/survivor/ajustes.tsv (o el de fábrica). */
int SurvivorAjuste(std::string_view clave);
/** Avisa al actualizador de Android que el juego llegó al menú (si no, la próxima vez vuelve a la versión anterior). */
void SurvivorMarcarArranque();
/** Atajos de Tristram y zonas de Hellfire (Colmena, Cripta) que abre el progreso survivor. */
bool SurvivorZonaAbierta(int tipoDungeon);
int SurvivorEscalarDano(const Player &player, const Monster &monster, int dano);
int SurvivorPasosCaminar(const Player &player);
void SurvivorBonosObjetos(const Player &player, int &vida, int &armadura, int &danoPct, int &resFuego, int &resRayo, int &resMagia);

// ── Interfaz ──
bool SurvivorBloqueaJuego();
bool SurvivorUIActiva();
void SurvivorDibujarHUD(const Surface &out);
void SurvivorDibujarVentana(const Surface &out);
bool SurvivorUIClick(Point posicion);
/** Arrastrar (1) o soltar (2) en el editor de interfaz. */
bool SurvivorUIPuntero(int tipo, Point posicion);
void SurvivorUIBoton(ControllerButton boton);
bool SurvivorUITecla(int tecla);

} // namespace devilution
