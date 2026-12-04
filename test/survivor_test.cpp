#include <cstddef>
#include <string>

#include <gtest/gtest.h>

#include "multi.h"
#include "player.h"
#include "survivor/survivor.hpp"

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
	modificado[1] = 3; // nivel de la primera skill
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
	grande[1] = 99; // nivel imposible: se recorta a 5
	Cargar(grande);
	EXPECT_EQ(static_cast<int>(Guardar()[1]), 5);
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

} // namespace
} // namespace devilution
