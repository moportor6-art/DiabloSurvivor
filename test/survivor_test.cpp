#include <cstddef>
#include <string>

#include <gtest/gtest.h>

#include "multi.h"
#include "player.h"
#include "survivor/interfaz.hpp"
#include "survivor/survivor.hpp"
#include "utils/display.h"
#include "utils/paths.h"

namespace devilution {
namespace {

std::string Guardar()
{
	return SurvivorSerializar();
}

void Cargar(const std::string &datos)
{
	SurvivorDeserializar(reinterpret_cast<const std::byte *>(datos.data()), datos.size());
}

TEST(Survivor, ClasicoNoActivaElModo)
{
	SurvivorModoElegido = false;
	gbIsMultiplayer = false;
	EXPECT_FALSE(SurvivorActivo());
	SurvivorModoElegido = true;
	gbIsMultiplayer = true;
	EXPECT_FALSE(SurvivorActivo()); // multijugador siempre es clásico
	gbIsMultiplayer = false;
	EXPECT_TRUE(SurvivorActivo());
	SurvivorModoElegido = false;
}

TEST(Survivor, GuardadoIdaYVuelta)
{
	SurvivorNuevoHeroe();
	const std::string vacio = Guardar();
	Cargar(vacio);
	EXPECT_EQ(Guardar(), vacio);

	std::string modificado = vacio;
	modificado[2] = 3; // nivel de la primera skill (el byte 1 es cuántas skills hay)
	Cargar(modificado);
	EXPECT_EQ(Guardar(), modificado);
}

TEST(Survivor, DatosRotosNoRompenNada)
{
	SurvivorNuevoHeroe();
	const std::string vacio = Guardar();
	Cargar(std::string("\x01\x02", 2)); // truncado
	EXPECT_EQ(Guardar(), vacio);
	Cargar(std::string("\x63", 1)); // otra versión
	EXPECT_EQ(Guardar(), vacio);
	SurvivorDeserializar(nullptr, 0);
	EXPECT_EQ(Guardar(), vacio);

	std::string grande = vacio;
	grande[2] = 99; // nivel imposible: se recorta a 5
	Cargar(grande);
	EXPECT_EQ(static_cast<int>(Guardar()[2]), 5);
}

TEST(Survivor, LeeGuardadoVersion1)
{
	// versión 1: 10 skills, 10 evoluciones, 8 stats, puntos, cartas, reliquias, sinergias, 25 pisos de 8 bytes, muertes, recompensas
	std::string v1(1 + 10 + 10 + 8 + 2 + 2 + 2 + 1 + 6 + 25 * 8 + 4 + 1, '\0');
	v1[0] = 1;
	v1[1] = 2; // nivel 2 en la primera skill
	Cargar(v1);
	const std::string ahora = Guardar();
	EXPECT_EQ(static_cast<int>(ahora[0]), 2);
	EXPECT_EQ(static_cast<int>(ahora[2]), 2);
}

TEST(Survivor, SinModoNoHayBonos)
{
	SurvivorModoElegido = false;
	Player jugador {};
	int vida = 0, armadura = 0, dano = 0, rf = 0, rr = 0, rm = 0;
	SurvivorBonosObjetos(jugador, vida, armadura, dano, rf, rr, rm);
	EXPECT_EQ(vida + armadura + dano + rf + rr + rm, 0);
	EXPECT_TRUE(SurvivorPuedeBajar());
	EXPECT_FALSE(SurvivorBloqueaJuego());
}

TEST(Survivor, AjustesDelArchivo)
{
	// El archivo de assets trae los mismos valores que los de fábrica; una clave desconocida da 0.
	EXPECT_EQ(SurvivorAjuste("oleadas_por_piso"), 3);
	EXPECT_EQ(SurvivorAjuste("carga_definitiva"), 50);
	EXPECT_EQ(SurvivorAjuste("invasion_s"), 90);
	EXPECT_EQ(SurvivorAjuste("no_existe"), 0);
}

TEST(Survivor, EditorDeInterfazArrastra)
{
	paths::SetPrefPath(::testing::TempDir());
	gnScreenWidth = 640;
	gnScreenHeight = 480;
	InterfazTomarBase();
	const Displacement antes = InterfazDesplazamiento(PiezaUI::Definitiva);
	const Circle boton = InterfazBoton(PiezaUI::Definitiva);
	ASSERT_GT(boton.radius, 0);
	EditorAbrir();
	EXPECT_TRUE(EditorActivo());
	const Point dentro = boton.position + Displacement { boton.radius - 2, 0 };
	EXPECT_TRUE(EditorPuntero(0, dentro));
	EXPECT_TRUE(EditorPuntero(1, dentro + Displacement { 30, 10 }));
	EXPECT_TRUE(EditorPuntero(2, dentro + Displacement { 30, 10 }));
	const Displacement esperado = antes + Displacement { 30, 10 };
	EXPECT_EQ(InterfazDesplazamiento(PiezaUI::Definitiva), esperado);
	EditorCerrar();
	EXPECT_FALSE(EditorActivo());
	EXPECT_FALSE(EditorPuntero(0, dentro)); // cerrado: no se come los toques
}

} // namespace
} // namespace devilution
