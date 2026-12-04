/**
 * @file survivor/survivor.cpp
 *
 * Modo Survivor: todo vive aquí para no tocar más de lo necesario el motor de DevilutionX.
 * Los ganchos del motor (diablo.cpp, items.cpp, missiles.cpp, monster.cpp, player.cpp, pfile.cpp,
 * trigs.cpp, scrollrt.cpp) llaman a estas funciones solo cuando SurvivorActivo() es verdadero.
 */
#include "survivor/survivor.hpp"
#include "survivor/interfaz.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <bitset>
#include <cstring>
#include <random>
#include <string_view>
#include <vector>

#ifdef USE_SDL3
#include <SDL3/SDL_keycode.h>
#else
#include <SDL.h>
#endif

#include "utils/sdl_compat.h"

#include "control/control.hpp"
#include "controls/control_mode.hpp"
#ifndef USE_SDL1
#include "controls/touch/gamepad.h"
#endif
#include "diablo.h"
#include "effects.h"
#include "engine/backbuffer_state.hpp"
#include "engine/point.hpp"
#include "engine/random.hpp"
#include "engine/render/primitive_render.hpp"
#include "engine/render/text_render.hpp"
#include "game_mode.hpp"
#include "items.h"
#include "levels/gendung.h"
#include "levels/trigs.h"
#include "missiles.h"
#include "monster.h"
#include "msg.h"
#include "multi.h"
#include "player.h"
#include "plrmsg.h"
#include "spells.h"
#include "tables/monstdat.h"
#include "tables/spelldat.h"
#include "tables/textdat.h"
#include "data/file.hpp"
#include "data/iterators.hpp"
#include "utils/file_util.h"
#include "utils/paths.h"
#include "utils/str_cat.hpp"

namespace devilution {

#if defined(__ANDROID__) && !defined(TERMUX)
void AndroidBuscarActualizaciones(); // platform/android/android.cpp
#endif

bool SurvivorModoElegido = false;

namespace {

constexpr int TicksPorSegundo = 20;
constexpr int MaxSkills = 6;
constexpr int MaxSinergias = 3;
constexpr int MaxPisos = 25;
constexpr uint8_t VersionGuardado = 2;

/**
 * Ajustes de balance. Se leen de txtdata/survivor/ajustes.tsv (va en devilutionx.mpq): así el actualizador
 * de Android puede cambiar el balance bajando solo ese archivo, sin reinstalar la APK.
 * Si el archivo falta o trae un valor raro, se usa el de aquí.
 */
struct Ajuste {
	const char *clave;
	int valor;
	int min;
	int max;
};

std::array<Ajuste, 19> Ajustes { {
	{ "oleadas_por_piso", 3, 1, 10 },
	{ "meta_base", 12, 1, 500 },
	{ "meta_por_piso", 2, 0, 50 },
	{ "meta_por_oleada", 6, 0, 100 },
	{ "espera_oleada_ticks", 40, 4, 400 },
	{ "espera_menos_por_piso", 2, 0, 20 },
	{ "espera_menos_por_oleada", 5, 0, 40 },
	{ "espera_minima_ticks", 10, 2, 200 },
	{ "descanso_entre_oleadas_s", 4, 0, 60 },
	{ "inicio_de_piso_s", 3, 0, 60 },
	{ "invasion_s", 90, 10, 1000 },
	{ "carga_definitiva", 50, 5, 1000 },
	{ "prob_anomalia", 40, 0, 100 },
	{ "prob_eco", 35, 0, 100 },
	{ "botin_oleada", 25, 0, 100 },
	{ "suerte_por_punto", 2, 0, 20 },
	{ "tope_monstruos_base", 35, 5, 180 },
	{ "tope_monstruos_por_piso", 5, 0, 20 },
	{ "duracion_furia_s", 8, 1, 60 },
} };

int Aj(std::string_view clave)
{
	for (const Ajuste &a : Ajustes)
		if (clave == a.clave)
			return a.valor;
	return 0;
}

void CargarAjustes()
{
	static bool cargados = false;
	if (cargados)
		return;
	cargados = true;
	std::expected<DataFile, DataFile::Error> archivo = DataFile::load("txtdata\\survivor\\ajustes.tsv");
	if (!archivo)
		return; // sin archivo: valores de fábrica
	for (DataFileRecord registro : *archivo) {
		FieldIterator campo = registro.begin();
		if (campo == registro.end())
			continue;
		const std::string clave { (*campo).value() };
		++campo;
		if (campo == registro.end())
			continue;
		int valor = 0;
		if (!(*campo).parseInt(valor).has_value())
			continue;
		for (Ajuste &a : Ajustes)
			if (clave == a.clave)
				a.valor = std::clamp(valor, a.min, a.max);
	}
}

#define OleadasPorPiso Aj("oleadas_por_piso")
#define CargaDefinitiva Aj("carga_definitiva")
#define TicksInvasion (Aj("invasion_s") * TicksPorSegundo)

// ─────────────────────────── Estadísticas survivor ───────────────────────────

enum Stat : uint8_t { Poder, Vida, Recarga, Alcance, Proyectiles, Velocidad, Armadura, Suerte, NumStats };

struct StatDef {
	const char *nombre;
	const char *efecto;
	uint8_t max;
};

constexpr std::array<StatDef, NumStats> Stats { {
	{ "Poder", "+5% de daño en skills y ataques", 30 },
	{ "Vida", "+8 de vida máxima y regeneración", 30 },
	{ "Recarga", "-4% de espera entre skills", 12 },
	{ "Alcance", "Las skills buscan enemigos más lejos", 8 },
	{ "Proyectiles", "+1 proyectil cada 3 puntos", 12 },
	{ "Velocidad", "Caminas más rápido", 4 },
	{ "Armadura", "+3 de armadura y +2% de resistencias", 25 },
	{ "Suerte", "+2% de objeto extra al matar", 20 },
} };

// ─────────────────────────── Skills ───────────────────────────

enum Elem : uint8_t { Fuego, Rayo, Sombra, Fisico };

enum class Patron : uint8_t {
	Objetivo,  // al enemigo más cercano
	Abanico,   // varios proyectiles abiertos hacia el objetivo
	Cruz,      // a 4 u 8 direcciones
	Propio,    // sale del jugador (nova, apocalipsis)
	Suelo,     // aparece en el suelo junto al objetivo (muro, guardián)
	Cuerpo,    // golpe físico alrededor del jugador
};

struct SkillDef {
	const char *nombre;
	const char *evo;
	const char *desc;
	const char *descEvo;
	SpellID hechizo;
	SpellID hechizoEvo;
	int espera; // en ticks
	Elem elem;
	Patron patron;
	Stat requisitoEvo;
	int8_t claseExclusiva; // -1: cualquiera
};

enum SkillId : uint8_t { Saeta, RayoCargado, Relampago, Ola, Muro, NovaSk, Guardian, Espiritu, Flechas, Torbellino, Rafaga, Cancion, Hachazo, MuroRayos, Inmolacion, ElementalSk, NumSkillsDef };
constexpr int PrimeraSkillHellfire = MuroRayos; // de aquí en adelante solo con los datos de Hellfire
constexpr int NumSkillsV1 = 10; // skills que existían en el guardado versión 1

const std::array<SkillDef, NumSkillsDef> Skills { {
	{ "Saeta de fuego", "Bola de fuego", "Dispara saetas de fuego al enemigo más cercano.", "Lanza bolas de fuego que explotan.", SpellID::Firebolt, SpellID::Fireball, 24, Fuego, Patron::Abanico, Poder, -1 },
	{ "Rayo cargado", "Cadena de rayos", "Chispas eléctricas que rebotan por el suelo.", "Rayos que saltan entre enemigos.", SpellID::ChargedBolt, SpellID::ChainLightning, 30, Rayo, Patron::Objetivo, Recarga, -1 },
	{ "Relámpago", "Tempestad", "Un relámpago recto que atraviesa enemigos.", "Relámpagos en 8 direcciones.", SpellID::Lightning, SpellID::Lightning, 40, Rayo, Patron::Objetivo, Alcance, -1 },
	{ "Ola de llamas", "Mar de llamas", "Una ola de fuego avanza hacia el enemigo.", "Olas de fuego en 4 direcciones.", SpellID::FlameWave, SpellID::FlameWave, 60, Fuego, Patron::Objetivo, Vida, -1 },
	{ "Muro de fuego", "Cruz ígnea", "Levanta un muro de fuego entre tú y la horda.", "Dos muros de fuego en cruz.", SpellID::FireWall, SpellID::FireWall, 100, Fuego, Patron::Suelo, Armadura, -1 },
	{ "Nova", "Apocalipsis", "Un anillo de rayos sale de ti.", "Fuego del infierno sobre todo lo que ves.", SpellID::Nova, SpellID::Apocalypse, 90, Rayo, Patron::Propio, Poder, -1 },
	{ "Guardián", "Guardianes", "Invoca una cabeza de fuego que dispara sola.", "Invoca tres guardianes.", SpellID::Guardian, SpellID::Guardian, 140, Fuego, Patron::Suelo, Suerte, -1 },
	{ "Espíritu óseo", "Legión ósea", "Un espíritu persigue y arranca vida al enemigo.", "Tres espíritus a la vez.", SpellID::BoneSpirit, SpellID::BoneSpirit, 80, Sombra, Patron::Objetivo, Proyectiles, -1 },
	{ "Flechas", "Lluvia de flechas", "Flechas automáticas con el daño de tu arma.", "Flechas en 8 direcciones.", SpellID::Null, SpellID::Null, 18, Fisico, Patron::Abanico, Velocidad, static_cast<int8_t>(HeroClass::Rogue) },
	{ "Torbellino", "Tormenta de acero", "Giras golpeando con tu arma a los que te rodean.", "Más radio y doble golpe.", SpellID::Null, SpellID::Null, 22, Fisico, Patron::Cuerpo, Vida, static_cast<int8_t>(HeroClass::Warrior) },
	{ "Ráfaga de golpes", "Puños de trueno", "Golpeas a los 3 enemigos más cercanos.", "Golpeas a 6 enemigos y llegas más lejos.", SpellID::Null, SpellID::Null, 16, Fisico, Patron::Cuerpo, Velocidad, static_cast<int8_t>(HeroClass::Monk) },
	{ "Canción de acero", "Himno de guerra", "Tu canción cura un poco y corta a los que te rodean.", "Cura el doble y llega más lejos.", SpellID::Null, SpellID::Null, 40, Fisico, Patron::Cuerpo, Suerte, static_cast<int8_t>(HeroClass::Bard) },
	{ "Hachazo sísmico", "Terremoto", "Un hachazo que parte el suelo hacia el enemigo.", "El suelo se parte a tu alrededor.", SpellID::Null, SpellID::Null, 30, Fisico, Patron::Cuerpo, Poder, static_cast<int8_t>(HeroClass::Barbarian) },
	{ "Muro de rayos", "Cárcel de rayos", "Un muro eléctrico corta el paso a la horda.", "Dos muros de rayos en cruz.", SpellID::LightningWall, SpellID::LightningWall, 100, Rayo, Patron::Suelo, Alcance, -1 },
	{ "Inmolación", "Anillo de fuego", "Una onda de fuego sale de ti.", "Te rodea un anillo de fuego.", SpellID::Immolation, SpellID::RingOfFire, 80, Fuego, Patron::Propio, Armadura, -1 },
	{ "Elemental", "Tríada elemental", "Un espíritu de fuego busca al enemigo y estalla.", "Tres elementales a la vez.", SpellID::Elemental, SpellID::Elemental, 50, Fuego, Patron::Objetivo, Proyectiles, -1 },
} };

// ─────────────────────────── Reliquias (de Brechas Survivor) ───────────────────────────

enum Reliquia : uint8_t { Corazon, OjoVacio, RelojRoto, Caliz, Corona, Prisma, OjoHalcon, Ancla, Espejo, NumReliquias };

struct ReliquiaDef {
	const char *nombre;
	const char *desc;
};

constexpr std::array<ReliquiaDef, NumReliquias> Reliquias { {
	{ "Corazón de brecha", "+40 de vida máxima y te cura por completo." },
	{ "Ojo del vacío", "-15% de espera en todas las skills." },
	{ "Reloj roto", "Las oleadas piden un 30% menos de muertes." },
	{ "Cáliz de sangre", "Cada 15 muertes recuperas el 8% de la vida." },
	{ "Corona del errante", "+1 nivel a todas tus skills." },
	{ "Prisma", "+1 proyectil en todas las skills." },
	{ "Ojo de halcón", "Las skills buscan enemigos 3 casillas más lejos." },
	{ "Ancla", "+15 de armadura y +10% de resistencias." },
	{ "Espejo", "Los jefes reciben un 25% más de daño." },
} };

// ─────────────────────────── Anomalías de brecha ───────────────────────────

enum Anomalia : uint8_t { SinAnomalia, Horda, Colosal, Frenesi };
constexpr std::array<const char *, 4> NombreAnomalia { "", "Horda", "Jefe colosal", "Frenesí" };

// ─────────────────────────── Estado ───────────────────────────

struct Sinergia {
	uint8_t a;
	uint8_t b;
};

enum EstadoPiso : uint8_t { Sobreviviendo, BrechaAbierta, PisoLimpio };

struct Piso {
	uint32_t ticks = 0;
	uint8_t oleada = 0;          // oleada en curso (0..OleadasPorPiso-1)
	uint16_t muertesOleada = 0;  // muertes en la oleada en curso
	uint8_t estado = Sobreviviendo;
	uint8_t anomalia = SinAnomalia;
	int16_t jefe = -1; // UniqueMonsterType del jefe de brecha, -1 si es un campeón sin nombre
};

struct Estado {
	std::array<uint8_t, NumSkillsDef> nivel {};
	std::array<bool, NumSkillsDef> evo {};
	std::array<uint8_t, NumStats> stat {};
	uint16_t puntos = 0;
	uint16_t cartas = 0;
	uint16_t reliquias = 0;
	std::array<Sinergia, MaxSinergias> sinergias {};
	uint8_t numSinergias = 0;
	std::array<Piso, MaxPisos> pisos {};
	uint32_t muertes = 0;
	uint8_t recompensas = 0; // recompensas de brecha pendientes
	bool iniciado = false;
};

Estado E;

// Estado de la partida que no se guarda
std::array<int, NumSkillsDef> esperaSkill {};
int esperaSinergia = 0;
int esperaOleada = 0;
int tickCaza = 0;
int contadorCaliz = 0;
int tickRegen = 0;
std::bitset<MaxMonsters> deOleada;
int jefeMonstruo = -1;
std::minstd_rand rng { 0x5eed };

int Rnd(int n)
{
	return n <= 0 ? 0 : static_cast<int>(rng() % static_cast<unsigned>(n));
}

bool TieneReliquia(Reliquia r)
{
	return (E.reliquias & (1 << r)) != 0;
}

int NumSkills()
{
	int n = 0;
	for (uint8_t l : E.nivel)
		n += l > 0 ? 1 : 0;
	return n;
}

int8_t SkillPropia(HeroClass clase)
{
	switch (clase) {
	case HeroClass::Warrior:
		return Torbellino;
	case HeroClass::Barbarian:
		return Hachazo;
	case HeroClass::Monk:
		return Rafaga;
	case HeroClass::Bard:
		return Cancion;
	case HeroClass::Rogue:
		return Flechas;
	default:
		return Saeta;
	}
}

bool SkillPermitida(int s, const Player &player)
{
	if (s >= PrimeraSkillHellfire && !gbIsHellfire)
		return false;
	const int8_t ex = Skills[s].claseExclusiva;
	return ex < 0 || SkillPropia(player._pClass) == s;
}

Piso *PisoActual()
{
	if (leveltype == DTYPE_TOWN || setlevel || currlevel >= MaxPisos)
		return nullptr;
	return &E.pisos[currlevel];
}

int MetaOleada(int oleada)
{
	int meta = Aj("meta_base") + currlevel * Aj("meta_por_piso") + oleada * Aj("meta_por_oleada");
	if (TieneReliquia(RelojRoto))
		meta = meta * 7 / 10;
	return meta;
}

int descansoOleada = 0; // pausa entre oleadas (no se guarda)
Point ultimaPosicion {};
int ticksQuieto = 0;

// Definitiva (de Brechas): se carga matando y se lanza con E, tocando su botón o con L3.
int cargaDefinitiva = 0;
int furiaTicks = 0;      // Furia del Guerrero / Bárbaro
int vendavalPulsos = 0;  // Vendaval del Monje
int tickPulso = 0;

// Brecha en curso (no se guarda)
int ticksBrecha = 0;
bool invadida = false;
bool brechaEco = false;
int legadoPendiente = -1;

// Eco del caído: tu último héroe muerto en Survivor vuelve como jefe de una brecha.
struct Eco {
	bool hay = false;
	uint8_t clase = 0;
	uint8_t nivel = 0;
	std::string nombre;
};
Eco eco;
bool ecoLeido = false;
bool ecoRegistrado = false;

std::string RutaEco()
{
	return StrCat(paths::PrefPath(), "survivor_eco.txt");
}

const Eco &LeerEco()
{
	if (ecoLeido)
		return eco;
	ecoLeido = true;
	eco = {};
	FILE *f = OpenFile(RutaEco().c_str(), "rb");
	if (f == nullptr)
		return eco;
	int clase = 0;
	int nivel = 0;
	char nombre[64] = {};
	if (std::fscanf(f, "%d %d %63s", &clase, &nivel, nombre) == 3 && clase >= 0 && clase < 6 && nivel > 0 && nivel <= 50) {
		eco.hay = true;
		eco.clase = static_cast<uint8_t>(clase);
		eco.nivel = static_cast<uint8_t>(nivel);
		eco.nombre = nombre;
	}
	std::fclose(f);
	return eco;
}

void GuardarEco(const Player &player)
{
	FILE *f = OpenFile(RutaEco().c_str(), "wb");
	if (f == nullptr)
		return;
	std::string nombre = player._pName;
	std::replace(nombre.begin(), nombre.end(), ' ', '_');
	std::fprintf(f, "%d %d %s\n", static_cast<int>(player._pClass), player.getCharacterLevel(), nombre.c_str());
	std::fclose(f);
	ecoLeido = false;
}

void BorrarEco()
{
	RemoveFile(RutaEco().c_str());
	eco = {};
	ecoLeido = true;
}

void Mensaje(std::string_view texto, UiFlags color = UiFlags::ColorWhitegold)
{
	EventPlrMsg(texto, color);
}

// ─────────────────────────── Ventanas ───────────────────────────

enum class Ventana : uint8_t { Ninguna, Cartas, Stats, Recompensa };
enum class TipoCarta : uint8_t { NuevaSkill, SubirSkill, Evolucion, Sinergia, Reliquia, Curacion, Legado };

struct Carta {
	TipoCarta tipo;
	uint8_t a;
	uint8_t b;
};

Ventana ventana = Ventana::Ninguna;
std::vector<Carta> cartas;
int seleccion = 0;

// ─────────────────────────── Utilidades de combate ───────────────────────────

bool MonstruoValido(const Monster &m)
{
	return !m.isPlayerMinion() && m.hitPoints > 0 && m.mode != MonsterMode::Death && (m.flags & MFLAG_HIDDEN) == 0 && m.isPossibleToHit()
	    && m.talkMsg == TEXT_NONE && m.position.tile != GolemHoldingCell;
}

int Distancia(Point a, Point b)
{
	return std::max(std::abs(a.x - b.x), std::abs(a.y - b.y));
}

int AlcanceSkills()
{
	return 7 + E.stat[Alcance] + (TieneReliquia(OjoHalcon) ? 3 : 0);
}

Monster *MasCercano(Point desde, int radio)
{
	Monster *mejor = nullptr;
	int dist = radio + 1;
	for (size_t i = 0; i < ActiveMonsterCount; i++) {
		Monster &m = Monsters[ActiveMonsters[i]];
		if (!MonstruoValido(m))
			continue;
		const int d = Distancia(desde, m.position.tile);
		if (d < dist && LineClearMissile(desde, m.position.tile)) {
			dist = d;
			mejor = &m;
		}
	}
	return mejor;
}

int NivelHechizo(int s)
{
	int lvl = E.nivel[s] * 2 + (E.evo[s] ? 4 : 0) + currlevel / 3 + (TieneReliquia(Corona) ? 2 : 0);
	return std::clamp(lvl, 1, 15);
}

int ProyectilesExtra()
{
	return E.stat[Proyectiles] / 3 + (TieneReliquia(Prisma) ? 1 : 0);
}

int EsperaDe(int s)
{
	int pct = 100 - 4 * E.stat[Recarga] - 6 * (E.nivel[s] - 1) - (TieneReliquia(OjoVacio) ? 15 : 0);
	for (int i = 0; i < E.numSinergias; i++)
		if (E.sinergias[i].a == s || E.sinergias[i].b == s)
			pct -= 15;
	pct = std::max(pct, 35);
	return std::max(6, Skills[s].espera * pct / 100);
}

void LanzarHechizo(Player &player, SpellID spell, Point src, Point dst, int lvl)
{
	const Direction dir = src == dst ? player._pdir : GetDirection(src, dst);
	const SpellData &data = GetSpellData(spell);
	for (MissileID m : data.sMissiles) {
		if (m == MissileID::Null)
			break;
		AddMissile(src, dst, dir, m, TARGET_MONSTERS, player, 0, lvl);
	}
	if (spell == SpellID::ChargedBolt) {
		for (int i = (lvl / 2) + 3; i > 0; i--)
			AddMissile(src, dst, dir, MissileID::ChargedBolt, TARGET_MONSTERS, player, 0, lvl);
	}
}

Point Desplazar(Point p, Direction d, int pasos)
{
	for (int i = 0; i < pasos; i++)
		p += d;
	return p;
}

void GolpeFisico(Player &player, Monster &m, int pct)
{
	int dano = RandomIntBetween(std::max(player._pIMinDam, 1), std::max(player._pIMaxDam, 1));
	dano += dano * player._pIBonusDam / 100 + player._pIBonusDamMod + player._pDamageMod / 2;
	dano = std::max(1, dano * pct / 100);
	m.tag(player);
	ApplyMonsterDamage(DamageType::Physical, m, Fixed26_6::fromInt(dano));
	if (m.hasNoLife())
		M_StartKill(m, player);
	else if (m.type().type != MT_GOLEM)
		M_StartHit(m, player, dano << 6);
}

void CurarPct(Player &player, int pct);

bool UsarSkill(Player &player, int s)
{
	const SkillDef &def = Skills[s];
	const Point yo = player.position.tile;
	const bool evo = E.evo[s];
	const int lvl = NivelHechizo(s);
	const SpellID hechizo = evo ? def.hechizoEvo : def.hechizo;

	if (s == Rafaga || s == Cancion || s == Hachazo) {
		const int pct = 45 + 12 * E.nivel[s];
		std::vector<Monster *> cerca;
		const int radio = s == Rafaga ? (evo ? 3 : 2) : (s == Cancion ? (evo ? 3 : 2) : (evo ? 3 : 4));
		for (size_t i = 0; i < ActiveMonsterCount; i++) {
			Monster &m = Monsters[ActiveMonsters[i]];
			if (MonstruoValido(m) && Distancia(yo, m.position.tile) <= radio)
				cerca.push_back(&m);
		}
		std::sort(cerca.begin(), cerca.end(), [&](const Monster *a, const Monster *b) { return Distancia(yo, a->position.tile) < Distancia(yo, b->position.tile); });
		if (s == Cancion) {
			CurarPct(player, evo ? 4 : 2);
		} else if (s == Rafaga) {
			cerca.resize(std::min<size_t>(cerca.size(), evo ? 6 : 3));
		} else if (!evo && !cerca.empty()) {
			// el hachazo solo pega en la línea hacia el enemigo más cercano
			const Direction hacia = GetDirection(yo, cerca[0]->position.tile);
			std::erase_if(cerca, [&](const Monster *m) {
				const Direction d = GetDirection(yo, m->position.tile);
				return d != hacia && d != Left(hacia) && d != Right(hacia);
			});
		}
		for (Monster *m : cerca)
			GolpeFisico(player, *m, pct);
		if (!cerca.empty())
			PlaySFX(SfxID::Swing);
		return !cerca.empty() || s == Cancion;
	}

	if (def.patron == Patron::Cuerpo) {
		const int radio = evo ? 2 : 1;
		bool golpeo = false;
		for (size_t i = 0; i < ActiveMonsterCount; i++) {
			Monster &m = Monsters[ActiveMonsters[i]];
			if (!MonstruoValido(m) || Distancia(yo, m.position.tile) > radio)
				continue;
			GolpeFisico(player, m, 50 + 12 * E.nivel[s]);
			if (evo && !m.hasNoLife())
				GolpeFisico(player, m, 50 + 12 * E.nivel[s]);
			golpeo = true;
		}
		if (golpeo)
			PlaySFX(SfxID::Swing);
		return golpeo;
	}

	Monster *objetivo = MasCercano(yo, AlcanceSkills());
	if (objetivo == nullptr)
		return false;
	const Point dst = objetivo->position.tile;
	const Direction hacia = GetDirection(yo, dst);

	if (s == Flechas) {
		const int n = 1 + (E.nivel[s] - 1) / 2 + ProyectilesExtra();
		if (evo) {
			for (int d = 0; d < 8; d++)
				AddMissile(yo, Desplazar(yo, static_cast<Direction>(d), 5), static_cast<Direction>(d), MissileID::Arrow, TARGET_MONSTERS, player, 0, 0);
		}
		for (int i = 0; i < n; i++) {
			const int abre = (i + 1) / 2 * ((i % 2) != 0 ? 1 : -1);
			const Point dest = abre == 0 ? dst : dst + Displacement { abre, -abre };
			AddMissile(yo, dest, hacia, MissileID::Arrow, TARGET_MONSTERS, player, 0, 0);
		}
		return true;
	}

	switch (def.patron) {
	case Patron::Abanico: {
		const int n = 1 + (E.nivel[s] >= 3 ? 1 : 0) + ProyectilesExtra();
		for (int i = 0; i < n; i++) {
			const int abre = (i + 1) / 2 * ((i % 2) != 0 ? 1 : -1);
			LanzarHechizo(player, hechizo, yo, abre == 0 ? dst : dst + Displacement { abre, -abre }, lvl);
		}
		break;
	}
	case Patron::Objetivo:
	case Patron::Cruz: {
		if (evo && (s == Relampago || s == Ola)) {
			const int paso = s == Relampago ? 1 : 2;
			for (int d = 0; d < 8; d += paso)
				LanzarHechizo(player, hechizo, yo, Desplazar(yo, static_cast<Direction>(d), 6), lvl);
			break;
		}
		int n = 1;
		if (s == Espiritu || s == ElementalSk)
			n = (evo ? 3 : 1) + ProyectilesExtra();
		else if (s == RayoCargado && !evo)
			n = 1 + ProyectilesExtra() / 2;
		for (int i = 0; i < n; i++)
			LanzarHechizo(player, hechizo, yo, dst, lvl);
		break;
	}
	case Patron::Propio:
		LanzarHechizo(player, hechizo, yo, yo, lvl);
		break;
	case Patron::Suelo: {
		if (s == Muro || s == MuroRayos) {
			if (Distancia(yo, dst) < 3)
				return false; // el muro también quema al que lo pisa: no lo pongas encima
			LanzarHechizo(player, hechizo, yo, dst, lvl);
			if (evo)
				LanzarHechizo(player, hechizo, yo, Desplazar(yo, Left(Left(hacia)), Distancia(yo, dst)), lvl);
		} else {
			const int n = evo ? 3 : 1;
			for (int i = 0; i < n; i++) {
				const Direction d = static_cast<Direction>((static_cast<int>(hacia) + i * 3) % 8);
				LanzarHechizo(player, hechizo, yo, Desplazar(yo, d, 2), lvl);
			}
		}
		break;
	}
	default:
		break;
	}
	return true;
}

/**
 * Auto apuntado y auto golpe: con el personaje quieto ataca solo al enemigo más cercano,
 * cuerpo a cuerpo si está pegado o a distancia si llevas arco. Moverte siempre tiene prioridad.
 */
void AutoAtaque(const Player &player)
{
	if (player.position.tile != ultimaPosicion || player.isWalking()) {
		ultimaPosicion = player.position.tile;
		ticksQuieto = 0;
		return;
	}
	if (++ticksQuieto < 3 || player._pmode != PM_STAND || player.destAction != ACTION_NONE || player.walkpath[0] != WALK_NONE)
		return;
	const bool arco = player.UsesRangedWeapon();
	Monster *objetivo = MasCercano(player.position.tile, arco ? AlcanceSkills() : 1);
	if (objetivo == nullptr)
		return;
	NetSendCmdParam1(true, arco ? CMD_RATTACKID : CMD_ATTACKID, static_cast<uint16_t>(objetivo->getId()));
}

std::vector<Monster *> EnRadio(Point centro, int radio)
{
	std::vector<Monster *> lista;
	for (size_t i = 0; i < ActiveMonsterCount; i++) {
		Monster &m = Monsters[ActiveMonsters[i]];
		if (MonstruoValido(m) && Distancia(centro, m.position.tile) <= radio)
			lista.push_back(&m);
	}
	return lista;
}

const char *NombreDefinitiva(HeroClass clase)
{
	switch (clase) {
	case HeroClass::Warrior: return "Furia";
	case HeroClass::Rogue: return "Andanada";
	case HeroClass::Sorcerer: return "Lluvia arcana";
	case HeroClass::Monk: return "Vendaval";
	case HeroClass::Bard: return "Cúpula sagrada";
	case HeroClass::Barbarian: return "Terremoto";
	default: return "Definitiva";
	}
}

bool LanzarDefinitiva(Player &player)
{
	if (cargaDefinitiva < CargaDefinitiva || leveltype == DTYPE_TOWN || player.hasNoLife())
		return false;
	cargaDefinitiva = 0;
	const Point yo = player.position.tile;
	switch (player._pClass) {
	case HeroClass::Warrior:
		furiaTicks = Aj("duracion_furia_s") * TicksPorSegundo; // girando con el arma
		break;
	case HeroClass::Rogue:
		for (int vuelta = 0; vuelta < 2; vuelta++)
			for (int d = 0; d < 8; d++) {
				const Direction dir = static_cast<Direction>(d);
				AddMissile(yo, Desplazar(yo, dir, 6), dir, MissileID::Arrow, TARGET_MONSTERS, player, 0, 0);
				AddMissile(yo, Desplazar(Desplazar(yo, dir, 6), Right(dir), 3), dir, MissileID::Arrow, TARGET_MONSTERS, player, 0, 0);
			}
		break;
	case HeroClass::Sorcerer:
		LanzarHechizo(player, SpellID::Apocalypse, yo, yo, 15);
		LanzarHechizo(player, SpellID::Nova, yo, yo, 15);
		break;
	case HeroClass::Monk:
		vendavalPulsos = 3;
		tickPulso = 0;
		break;
	case HeroClass::Bard:
		CurarPct(player, 60);
		for (Monster *m : EnRadio(yo, 5))
			GolpeFisico(player, *m, 120);
		break;
	default: // Bárbaro
		for (Monster *m : EnRadio(yo, 6))
			GolpeFisico(player, *m, 250);
		break;
	}
	PlaySFX(SfxID::QuestDone);
	Mensaje(StrCat("¡", NombreDefinitiva(player._pClass), "!"), UiFlags::ColorOrange);
	return true;
}

void ProcesarDefinitiva(Player &player)
{
	if (furiaTicks > 0 && --furiaTicks % 5 == 0) {
		for (Monster *m : EnRadio(player.position.tile, 2))
			GolpeFisico(player, *m, 150);
		PlaySFX(SfxID::Swing);
	}
	if (vendavalPulsos > 0 && ++tickPulso >= 6) {
		tickPulso = 0;
		vendavalPulsos--;
		for (Monster *m : EnRadio(player.position.tile, 4))
			GolpeFisico(player, *m, 120);
		PlaySFX(SfxID::Swing2);
	}
}

// ─────────────────────────── Oleadas y brechas ───────────────────────────

int TopeMonstruos()
{
	return std::min<int>(static_cast<int>(MaxMonsters) - 20, Aj("tope_monstruos_base") + currlevel * Aj("tope_monstruos_por_piso"));
}

std::vector<size_t> TiposOleada()
{
	std::vector<size_t> tipos;
	for (size_t i = 0; i < LevelMonsterTypeCount; i++) {
		const CMonster &t = LevelMonsterTypes[i];
		if ((t.placeFlags & PLACE_SCATTER) != 0 && t.type != MT_GOLEM)
			tipos.push_back(i);
	}
	return tipos;
}

std::optional<Point> BuscarPunto(Point centro, int rmin, int rmax, bool fueraDeVista)
{
	for (int intento = 0; intento < 60; intento++) {
		const int r = rmin + Rnd(rmax - rmin + 1);
		const int dx = Rnd(2 * r + 1) - r;
		const int dy = (Rnd(2) == 0 ? -1 : 1) * (r - std::abs(dx) / 2);
		const Point p = centro + Displacement { dx, dy };
		if (SurvivorPuedeAparecer(p, fueraDeVista))
			return p;
	}
	return std::nullopt;
}

void SoltarOleada(const Player &player, const Piso &piso)
{
	const std::vector<size_t> tipos = TiposOleada();
	if (tipos.empty())
		return;
	int grupo = 2 + Rnd(2 + currlevel / 3);
	if (piso.estado == BrechaAbierta && piso.anomalia == Horda)
		grupo *= 2;
	const size_t tipo = tipos[Rnd(static_cast<int>(tipos.size()))];
	for (int i = 0; i < grupo && static_cast<int>(ActiveMonsterCount) < TopeMonstruos(); i++) {
		const std::optional<Point> p = BuscarPunto(player.position.tile, 8, 14, true);
		if (!p)
			return;
		const size_t id = ActiveMonsters[ActiveMonsterCount];
		SpawnMonster(*p, GetDirection(*p, player.position.tile), tipo);
		deOleada.set(id);
	}
}

void Cazar(const Player &player)
{
	for (size_t i = 0; i < ActiveMonsterCount; i++) {
		Monster &m = Monsters[ActiveMonsters[i]];
		if (!MonstruoValido(m) || Distancia(m.position.tile, player.position.tile) > 30)
			continue;
		m.activeForTicks = UINT8_MAX;
		m.enemyPosition = player.position.tile;
		m.enemy = player.getId();
		m.flags &= ~MFLAG_TARGETS_MONSTER;
	}
}

std::vector<UniqueMonsterType> CandidatosJefe(int nivel)
{
	static constexpr std::array Excluidos {
		UniqueMonsterType::Garbud, UniqueMonsterType::SkeletonKing, UniqueMonsterType::Zhar, UniqueMonsterType::SnotSpill,
		UniqueMonsterType::Lazarus, UniqueMonsterType::RedVex, UniqueMonsterType::BlackJade, UniqueMonsterType::Lachdan,
		UniqueMonsterType::WarlordOfBlood, UniqueMonsterType::Butcher, UniqueMonsterType::HorkDemon, UniqueMonsterType::Defiler,
		UniqueMonsterType::NaKrul
	};
	std::vector<UniqueMonsterType> lista;
	for (size_t u = 0; u < UniqueMonstersData.size(); u++) {
		const UniqueMonsterData &d = UniqueMonstersData[u];
		const auto tipo = static_cast<UniqueMonsterType>(u);
		if (d.mlevel <= nivel || d.mlevel > nivel + 4)
			continue;
		if (std::find(Excluidos.begin(), Excluidos.end(), tipo) != Excluidos.end())
			continue;
		if (!gbIsHellfire && d.mlevel > 16)
			continue;
		lista.push_back(tipo);
	}
	return lista;
}

void AbrirBrecha(Player &player, Piso &piso)
{
	std::optional<Point> pos = BuscarPunto(player.position.tile, 4, 7, false);
	if (!pos)
		pos = BuscarPunto(player.position.tile, 1, 3, false);
	if (!pos)
		return; // sin hueco libre: se vuelve a intentar en el siguiente tick
	piso.estado = BrechaAbierta;
	piso.anomalia = currlevel >= 2 && Rnd(100) < Aj("prob_anomalia") ? static_cast<uint8_t>(1 + Rnd(3)) : SinAnomalia;
	ticksBrecha = 0;
	invadida = false;
	brechaEco = LeerEco().hay && eco.nivel >= 3 && Rnd(100) < Aj("prob_eco");
	if (brechaEco)
		piso.anomalia = SinAnomalia;

	Monster *jefe = nullptr;
	if (piso.jefe >= 0 && !brechaEco)
		jefe = SurvivorColocarUnico(static_cast<UniqueMonsterType>(piso.jefe), *pos);
	if (jefe == nullptr) {
		// Sin único disponible: el monstruo más fuerte del piso sale como campeón.
		const std::vector<size_t> tipos = TiposOleada();
		if (!tipos.empty()) {
			const size_t tipo = *std::max_element(tipos.begin(), tipos.end(), [](size_t a, size_t b) {
				return LevelMonsterTypes[a].data().level < LevelMonsterTypes[b].data().level;
			});
			jefe = AddMonster(*pos, Direction::South, tipo, true);
			if (jefe != nullptr) {
				jefe->maxHitPoints = jefe->maxHitPoints * (6 + currlevel / 2 + (brechaEco ? eco.nivel / 4 : 0));
				jefe->hitPoints = jefe->maxHitPoints;
				jefe->minDamage = static_cast<uint8_t>(std::min(255, jefe->minDamage * 2));
				jefe->maxDamage = static_cast<uint8_t>(std::min(255, jefe->maxDamage * 2));
			}
		}
		piso.jefe = -1;
	}
	if (jefe == nullptr) {
		piso.estado = PisoLimpio;
		return;
	}
	if (piso.anomalia == Colosal) {
		jefe->maxHitPoints = jefe->maxHitPoints * 2;
		jefe->hitPoints = jefe->maxHitPoints;
	} else if (piso.anomalia == Frenesi) {
		jefe->minDamage = static_cast<uint8_t>(std::min(255, jefe->minDamage * 3 / 2));
		jefe->maxDamage = static_cast<uint8_t>(std::min(255, jefe->maxDamage * 3 / 2));
	}
	jefe->activeForTicks = UINT8_MAX;
	jefe->enemyPosition = player.position.tile;
	jefeMonstruo = static_cast<int>(jefe->getId());
	AddMissile(*pos, *pos, Direction::South, MissileID::RedPortal, TARGET_MONSTERS, player, 0, 0); // portal visual: se apaga solo
	PlaySFX(SfxID::SpellPortal);
	std::string texto = brechaEco ? StrCat("¡Una brecha! Sale el eco de ", eco.nombre, " (Nv ", eco.nivel, ")")
	                              : StrCat("¡Se abrió una brecha! Sale ", jefe->name());
	if (piso.anomalia != SinAnomalia)
		StrAppend(texto, " (anomalía: ", NombreAnomalia[piso.anomalia], ")");
	Mensaje(texto, UiFlags::ColorRed);
}

// ─────────────────────────── Cartas ───────────────────────────

void Barajar(std::vector<Carta> &v)
{
	for (size_t i = v.size(); i > 1; i--)
		std::swap(v[i - 1], v[static_cast<size_t>(Rnd(static_cast<int>(i)))]);
}

void PrepararCartasNivel(const Player &player)
{
	std::vector<Carta> pool;
	for (int s = 0; s < NumSkillsDef; s++) {
		if (E.nivel[s] == 0 && !SkillPermitida(s, player))
			continue;
		if (E.nivel[s] > 0 && E.nivel[s] < 5)
			pool.push_back({ TipoCarta::SubirSkill, static_cast<uint8_t>(s), 0 });
		else if (E.nivel[s] == 0 && NumSkills() < MaxSkills)
			pool.push_back({ TipoCarta::NuevaSkill, static_cast<uint8_t>(s), 0 });
	}
	Barajar(pool);
	if (pool.size() > 3)
		pool.resize(3);
	if (pool.empty())
		pool.push_back({ TipoCarta::Curacion, 0, 0 });
	cartas = std::move(pool);
}

void PrepararRecompensa(int cuantas)
{
	std::vector<Carta> evo;
	std::vector<Carta> sin;
	std::vector<Carta> rel;
	for (int s = 0; s < NumSkillsDef; s++)
		if (E.nivel[s] >= 5 && !E.evo[s] && E.stat[Skills[s].requisitoEvo] >= 3)
			evo.push_back({ TipoCarta::Evolucion, static_cast<uint8_t>(s), 0 });
	if (E.numSinergias < MaxSinergias) {
		for (int a = 0; a < NumSkillsDef; a++)
			for (int b = a + 1; b < NumSkillsDef; b++) {
				if (E.nivel[a] < 3 || E.nivel[b] < 3)
					continue;
				bool usada = false;
				for (int i = 0; i < E.numSinergias; i++)
					usada |= (E.sinergias[i].a == a || E.sinergias[i].b == a || E.sinergias[i].a == b || E.sinergias[i].b == b);
				if (!usada)
					sin.push_back({ TipoCarta::Sinergia, static_cast<uint8_t>(a), static_cast<uint8_t>(b) });
			}
	}
	for (int r = 0; r < NumReliquias; r++)
		if (!TieneReliquia(static_cast<Reliquia>(r)))
			rel.push_back({ TipoCarta::Reliquia, static_cast<uint8_t>(r), 0 });
	Barajar(evo);
	Barajar(sin);
	Barajar(rel);

	cartas.clear();
	if (legadoPendiente >= 0)
		cartas.push_back({ TipoCarta::Legado, static_cast<uint8_t>(legadoPendiente), 0 });
	// Como en Brechas: si hay evolución lista sale primero, luego una sinergia y el resto reliquias.
	if (!evo.empty())
		cartas.push_back(evo[0]);
	if (!sin.empty())
		cartas.push_back(sin[0]);
	for (size_t i = 0; i < rel.size() && static_cast<int>(cartas.size()) < cuantas; i++)
		cartas.push_back(rel[i]);
	for (size_t i = 1; i < evo.size() && static_cast<int>(cartas.size()) < cuantas; i++)
		cartas.push_back(evo[i]);
	if (cartas.empty())
		cartas.push_back({ TipoCarta::Curacion, 0, 0 });
}

std::string NombreSinergia(int a, int b)
{
	const Elem x = std::min(Skills[a].elem, Skills[b].elem);
	const Elem y = std::max(Skills[a].elem, Skills[b].elem);
	static constexpr const char *Tabla[4][4] = {
		{ "Infierno", "Tormenta ígnea", "Fuego negro", "Acero fundido" },
		{ "", "Tempestad", "Eclipse", "Acero tronante" },
		{ "", "", "Legión", "Filo espectral" },
		{ "", "", "", "Danza de acero" },
	};
	return Tabla[x][y];
}

std::string TituloCarta(const Carta &c)
{
	switch (c.tipo) {
	case TipoCarta::NuevaSkill:
		return Skills[c.a].nombre;
	case TipoCarta::SubirSkill:
		return StrCat(Skills[c.a].nombre, " ", E.nivel[c.a] + 1);
	case TipoCarta::Evolucion:
		return Skills[c.a].evo;
	case TipoCarta::Sinergia:
		return NombreSinergia(c.a, c.b);
	case TipoCarta::Reliquia:
		return Reliquias[c.a].nombre;
	case TipoCarta::Legado:
		return StrCat("Legado: ", Skills[c.a].nombre);
	default:
		return "Respiro";
	}
}

std::string TipoTexto(const Carta &c)
{
	switch (c.tipo) {
	case TipoCarta::NuevaSkill:
		return "Skill nueva";
	case TipoCarta::SubirSkill:
		return "Mejora";
	case TipoCarta::Evolucion:
		return "Evolución";
	case TipoCarta::Sinergia:
		return "Sinergia";
	case TipoCarta::Reliquia:
		return "Reliquia";
	case TipoCarta::Legado:
		return "Eco del caído";
	default:
		return "Curación";
	}
}

std::string DescCarta(const Carta &c)
{
	switch (c.tipo) {
	case TipoCarta::NuevaSkill:
		return Skills[c.a].desc;
	case TipoCarta::SubirSkill:
		return "Más daño y menos espera.";
	case TipoCarta::Evolucion:
		return Skills[c.a].descEvo;
	case TipoCarta::Sinergia:
		return StrCat(Skills[c.a].nombre, " + ", Skills[c.b].nombre, ": las dos esperan menos y cada 4 s atacan juntas.");
	case TipoCarta::Reliquia:
		return Reliquias[c.a].desc;
	case TipoCarta::Legado:
		return StrCat("Tu héroe caído te deja su skill propia (", Skills[c.a].desc, ")");
	default:
		return "Te cura por completo.";
	}
}

void CurarPct(Player &player, int pct)
{
	const Fixed26_6 extra = player._pMaxHP * pct / 100;
	const Fixed26_6 antes = player._pHitPoints;
	player._pHitPoints = std::min(player._pHitPoints + extra, player._pMaxHP);
	player._pHPBase += player._pHitPoints - antes;
	RedrawComponent(PanelDrawComponent::Health);
}

void AplicarCarta(Player &player, const Carta &c)
{
	switch (c.tipo) {
	case TipoCarta::NuevaSkill:
	case TipoCarta::SubirSkill:
		E.nivel[c.a] = std::min<uint8_t>(5, E.nivel[c.a] + 1);
		break;
	case TipoCarta::Evolucion:
		E.evo[c.a] = true;
		break;
	case TipoCarta::Sinergia:
		if (E.numSinergias < MaxSinergias)
			E.sinergias[E.numSinergias++] = { c.a, c.b };
		break;
	case TipoCarta::Reliquia:
		E.reliquias |= static_cast<uint16_t>(1 << c.a);
		CalcPlrInv(player, true);
		if (c.a == Corazon)
			player.RestoreFullLife();
		break;
	case TipoCarta::Legado:
		if (E.nivel[c.a] > 0 || NumSkills() < MaxSkills)
			E.nivel[c.a] = std::min<uint8_t>(5, E.nivel[c.a] + 1);
		else
			player.RestoreFullLife();
		break;
	default:
		player.RestoreFullLife();
		break;
	}
	PlaySFX(SfxID::QuestDone);
	Mensaje(StrCat(TipoTexto(c), ": ", TituloCarta(c)));
}

void AbrirSiguienteVentana(const Player &player)
{
	if (E.recompensas > 0) {
		const Piso *piso = PisoActual();
		PrepararRecompensa(piso != nullptr && piso->anomalia != SinAnomalia ? 4 : 3);
		ventana = Ventana::Recompensa;
	} else if (E.cartas > 0) {
		PrepararCartasNivel(player);
		ventana = Ventana::Cartas;
	} else if (E.puntos > 0) {
		ventana = Ventana::Stats;
	} else {
		ventana = Ventana::Ninguna;
	}
	seleccion = 0;
}

void Elegir(int i)
{
	if (i < 0 || i >= static_cast<int>(cartas.size()))
		return;
	Player &player = *MyPlayer;
	AplicarCarta(player, cartas[i]);
	if (ventana == Ventana::Recompensa) {
		E.recompensas--;
		legadoPendiente = -1;
	} else
		E.cartas--;
	AbrirSiguienteVentana(player);
}

void SubirStat(int s)
{
	if (s < 0 || s >= NumStats || E.puntos == 0 || E.stat[s] >= Stats[s].max)
		return;
	E.stat[s]++;
	E.puntos--;
	Player &player = *MyPlayer;
	CalcPlrInv(player, true);
	PlaySFX(SfxID::ItemArmor);
	if (E.puntos == 0)
		AbrirSiguienteVentana(player);
}

void IniciarSiHaceFalta(const Player &player)
{
	if (E.iniciado)
		return;
	E = {};
	E.iniciado = true;
	E.nivel[SkillPropia(player._pClass)] = 1;
	// Un héroe que ya subió niveles en clásico recibe sus cartas y puntos survivor.
	const int niveles = player.getCharacterLevel() - 1;
	E.cartas = static_cast<uint16_t>(niveles);
	E.puntos = static_cast<uint16_t>(niveles * 3);
}

// ─────────────────────────── Dibujo ───────────────────────────

void Texto(const Surface &out, std::string_view t, int x, int y, int w, UiFlags flags)
{
	DrawString(out, t, Rectangle { { x, y }, { w, 14 } }, { .flags = flags | UiFlags::FontSize12 });
}

Rectangle BotonSurvivor;
Rectangle BotonDefinitiva;
std::vector<Rectangle> zonasCartas;
std::vector<Rectangle> zonasStats;
Rectangle zonaListo;
Rectangle zonaEditar;
Rectangle zonaActualizar;

Rectangle PanelCentral(const Surface &out, int w, int h)
{
	const int x = std::max(0, (out.w() - w) / 2);
	const int y = std::max(0, (out.h() - GetMainPanel().size.height - h) / 2);
	return { { x, y }, { std::min(w, out.w()), h } };
}

void Marco(const Surface &out, Rectangle r, uint8_t color)
{
	FillRect(out, r.position.x, r.position.y, r.size.width, 1, color);
	FillRect(out, r.position.x, r.position.y + r.size.height - 1, r.size.width, 1, color);
	FillRect(out, r.position.x, r.position.y, 1, r.size.height, color);
	FillRect(out, r.position.x + r.size.width - 1, r.position.y, 1, r.size.height, color);
}

void DibujarCartas(const Surface &out, std::string_view titulo)
{
	const int n = static_cast<int>(cartas.size());
	const int ancho = std::min(180, (out.w() - 40) / std::max(n, 1));
	const Rectangle panel = PanelCentral(out, ancho * n + 20 + (n - 1) * 6, 200);
	DrawHalfTransparentRectTo(out, panel.position.x, panel.position.y, panel.size.width, panel.size.height);
	Marco(out, panel, PAL8_YELLOW);
	Texto(out, titulo, panel.position.x, panel.position.y + 8, panel.size.width, UiFlags::ColorGold | UiFlags::AlignCenter);
	zonasCartas.clear();
	for (int i = 0; i < n; i++) {
		const Carta &c = cartas[i];
		const Rectangle r { { panel.position.x + 10 + i * (ancho + 6), panel.position.y + 32 }, { ancho, 140 } };
		zonasCartas.push_back(r);
		DrawHalfTransparentRectTo(out, r.position.x, r.position.y, r.size.width, r.size.height);
		Marco(out, r, i == seleccion ? PAL8_YELLOW : PAL16_GRAY + 8);
		const int x = r.position.x + 6;
		const int w = r.size.width - 12;
		Texto(out, StrCat(i + 1, " · ", TipoTexto(c)), x, r.position.y + 6, w, UiFlags::ColorBlue);
		Texto(out, TituloCarta(c), x, r.position.y + 24, w, c.tipo == TipoCarta::Evolucion || c.tipo == TipoCarta::Sinergia ? UiFlags::ColorOrange : UiFlags::ColorWhitegold);
		DrawString(out, WordWrapString(DescCarta(c), static_cast<unsigned>(w)), Rectangle { { x, r.position.y + 46 }, { w, 90 } },
		    { .flags = UiFlags::ColorWhite | UiFlags::FontSize12, .lineHeight = 13 });
	}
	Texto(out, "Toca una carta, pulsa 1-4 o elige con la cruceta y A", panel.position.x, panel.position.y + panel.size.height - 22, panel.size.width, UiFlags::ColorWhite | UiFlags::AlignCenter);
}

void DibujarStats(const Surface &out)
{
	constexpr int Fila = 26; // filas altas: se tocan bien con el dedo
	const Rectangle panel = PanelCentral(out, 460, 78 + NumStats * Fila);
	DrawHalfTransparentRectTo(out, panel.position.x, panel.position.y, panel.size.width, panel.size.height);
	Marco(out, panel, PAL8_YELLOW);
	Texto(out, StrCat("Estadísticas survivor · Puntos: ", E.puntos), panel.position.x, panel.position.y + 8, panel.size.width, UiFlags::ColorGold | UiFlags::AlignCenter);
	zonasStats.clear();
	for (int s = 0; s < NumStats; s++) {
		const Rectangle r { { panel.position.x + 10, panel.position.y + 30 + s * Fila }, { panel.size.width - 20, Fila - 3 } };
		zonasStats.push_back(r);
		if (s == seleccion)
			Marco(out, r, PAL8_YELLOW);
		const bool lleno = E.stat[s] >= Stats[s].max;
		Texto(out, StrCat(Stats[s].nombre, " ", E.stat[s], "/", Stats[s].max), r.position.x + 6, r.position.y + 6, 130, UiFlags::ColorWhitegold);
		Texto(out, Stats[s].efecto, r.position.x + 140, r.position.y + 6, r.size.width - 190, UiFlags::ColorWhite);
		const Rectangle mas { { r.position.x + r.size.width - 44, r.position.y + 1 }, { 42, r.size.height - 2 } };
		if (!lleno && E.puntos > 0)
			Marco(out, mas, PAL8_YELLOW);
		Texto(out, lleno ? "máx" : (E.puntos > 0 ? "+" : ""), mas.position.x, mas.position.y + 5, mas.size.width, UiFlags::ColorGold | UiFlags::AlignCenter);
	}
	zonaListo = { { panel.position.x + panel.size.width / 2 + 10, panel.position.y + panel.size.height - 38 }, { 130, 30 } };
	Marco(out, zonaListo, seleccion == NumStats ? PAL8_YELLOW : PAL16_GRAY + 8);
	Texto(out, "Listo", zonaListo.position.x, zonaListo.position.y + 8, zonaListo.size.width, UiFlags::ColorWhitegold | UiFlags::AlignCenter);
	zonaEditar = { { panel.position.x + panel.size.width / 2 - 150, panel.position.y + panel.size.height - 38 }, { 150, 30 } };
	Marco(out, zonaEditar, PAL16_GRAY + 8);
	Texto(out, "Editar interfaz", zonaEditar.position.x, zonaEditar.position.y + 8, zonaEditar.size.width, UiFlags::ColorBlue | UiFlags::AlignCenter);
#if defined(__ANDROID__) && !defined(TERMUX)
	zonaActualizar = { { panel.position.x + panel.size.width - 150, panel.position.y + 4 }, { 140, 22 } };
	Marco(out, zonaActualizar, PAL16_GRAY + 8);
	Texto(out, "Actualizaciones", zonaActualizar.position.x, zonaActualizar.position.y + 4, zonaActualizar.size.width, UiFlags::ColorBlue | UiFlags::AlignCenter);
#endif
}

bool Dentro(Rectangle r, Point p)
{
	return p.x >= r.position.x && p.y >= r.position.y && p.x < r.position.x + r.size.width && p.y < r.position.y + r.size.height;
}

void ConfirmarSeleccion()
{
	if (ventana == Ventana::Stats) {
		if (seleccion == NumStats)
			ventana = Ventana::Ninguna;
		else
			SubirStat(seleccion);
	} else {
		Elegir(seleccion);
	}
}

void MoverSeleccion(int delta)
{
	const int n = ventana == Ventana::Stats ? NumStats + 1 : static_cast<int>(cartas.size());
	if (n > 0)
		seleccion = (seleccion + delta + n) % n;
}

// ─────────────────────────── Flecha de objetivo ───────────────────────────

/** A dónde ir: enemigos lejanos durante la oleada, el jefe en la brecha y las escaleras con el piso limpio. */
std::optional<Point> ObjetivoFlecha(const Player &player, const Piso &piso, std::string &etiqueta, uint8_t &color)
{
	const Point yo = player.position.tile;
	if (piso.estado == PisoLimpio) {
		std::optional<Point> mejor;
		for (int i = 0; i < numtrigs; i++) {
			if (trigs[i]._tmsg != WM_DIABNEXTLVL)
				continue;
			if (!mejor || Distancia(yo, trigs[i].position) < Distancia(yo, *mejor))
				mejor = trigs[i].position;
		}
		etiqueta = leveltype == DTYPE_TOWN ? "Catedral" : "Escaleras";
		color = PAL8_YELLOW;
		return mejor;
	}
	if (piso.estado == BrechaAbierta && jefeMonstruo >= 0) {
		etiqueta = "Jefe";
		color = PAL8_RED;
		return Monsters[jefeMonstruo].position.tile;
	}
	// Oleada: solo si no hay nadie cerca, señala al enemigo más próximo.
	Monster *cercano = nullptr;
	int dist = 999;
	for (size_t i = 0; i < ActiveMonsterCount; i++) {
		Monster &m = Monsters[ActiveMonsters[i]];
		if (!MonstruoValido(m))
			continue;
		const int d = Distancia(yo, m.position.tile);
		if (d < dist) {
			dist = d;
			cercano = &m;
		}
	}
	if (cercano == nullptr || dist <= 8)
		return std::nullopt;
	etiqueta = "Enemigos";
	color = PAL16_GRAY + 2;
	return cercano->position.tile;
}

void Pixel(const Surface &out, int x, int y, uint8_t color)
{
	if (x >= 0 && y >= 0 && x < out.w() && y < out.h())
		out.SetPixel({ x, y }, color);
}

bool BotonesTactilesVisibles()
{
	return ControlMode == ControlTypes::VirtualGamepad || EditorActivo();
}

int InicioListaSkills()
{
#ifndef USE_SDL1
	if (ControlMode == ControlTypes::VirtualGamepad) {
		const Rectangle &menu = VirtualGamepadState.menuPanel.area;
		if (menu.size.height > 0)
			return menu.position.y + menu.size.height + 6;
	}
#endif
	return 8;
}

/** Botones táctiles survivor: definitiva (con su carga) y estadísticas (con los puntos pendientes). */
void DibujarBotonesTactiles(const Surface &out, const Player &player)
{
	if (!BotonesTactilesVisibles() || leveltype == DTYPE_TOWN && !EditorActivo())
		return;
	auto boton = [&](PiezaUI pieza, std::string_view arriba, std::string_view abajo, int carga, bool brilla) {
		const Circle c = InterfazBoton(pieza);
		if (c.radius <= 0)
			return;
		const int lado = 2 * c.radius;
		const int x = c.position.x - c.radius;
		const int y = c.position.y - c.radius;
		if (InterfazAlfa(pieza) >= 200)
			FillRect(out, x, y, lado, lado, PAL16_GRAY + 14);
		else
			DrawHalfTransparentRectTo(out, x, y, lado, lado);
		if (carga >= 0)
			FillRect(out, x + 2, y + lado - 6, (lado - 4) * carga / 100, 4, brilla ? PAL8_YELLOW : PAL8_BLUE + 2);
		Marco(out, { { x, y }, { lado, lado } }, brilla ? PAL8_YELLOW : PAL16_GRAY + 6);
		const UiFlags color = brilla ? UiFlags::ColorOrange : UiFlags::ColorWhitegold;
		Texto(out, arriba, x, c.position.y - 13, lado, color | UiFlags::AlignCenter);
		Texto(out, abajo, x, c.position.y + 1, lado, UiFlags::ColorWhite | UiFlags::AlignCenter);
	};
	const bool lista = cargaDefinitiva >= CargaDefinitiva;
	boton(PiezaUI::Definitiva, lista ? "¡YA!" : "DEF", NombreDefinitiva(player._pClass), 100 * cargaDefinitiva / std::max(1, CargaDefinitiva), lista);
	boton(PiezaUI::Estadisticas, "STATS", E.puntos > 0 ? StrCat("+", E.puntos) : std::string(), -1, E.puntos > 0);
}

void DibujarFlecha(const Surface &out, const Player &player, const Piso &piso)
{
	std::string etiqueta;
	uint8_t color = PAL8_YELLOW;
	const std::optional<Point> objetivo = ObjetivoFlecha(player, piso, etiqueta, color);
	if (!objetivo)
		return;
	const int tiles = Distancia(player.position.tile, *objetivo);
	if (tiles <= 2)
		return;
	// Vector en pantalla (isométrico: una casilla mide 64x32)
	const int dx = objetivo->x - player.position.tile.x;
	const int dy = objetivo->y - player.position.tile.y;
	const float vx = static_cast<float>(dx - dy) * 32.F;
	const float vy = static_cast<float>(dx + dy) * 16.F;
	const float largo = std::sqrt(vx * vx + vy * vy);
	if (largo < 1.F)
		return;
	const float ux = vx / largo;
	const float uy = vy / largo;
	const float cx = static_cast<float>(out.w()) / 2.F + ux * 80.F;
	const float cy = static_cast<float>(out.h() - GetMainPanel().size.height) / 2.F + uy * 60.F;
	// Triángulo: punta adelante, base atrás
	const float ax = cx + ux * 14.F, ay = cy + uy * 14.F;
	const float bx = cx - ux * 8.F - uy * 10.F, by = cy - uy * 8.F + ux * 10.F;
	const float qx = cx - ux * 8.F + uy * 10.F, qy = cy - uy * 8.F - ux * 10.F;
	auto lado = [](float x1, float y1, float x2, float y2, float x, float y) { return (x2 - x1) * (y - y1) - (y2 - y1) * (x - x1); };
	for (int y = static_cast<int>(cy) - 16; y <= static_cast<int>(cy) + 16; y++) {
		for (int x = static_cast<int>(cx) - 16; x <= static_cast<int>(cx) + 16; x++) {
			const float px = static_cast<float>(x), py = static_cast<float>(y);
			const float d1 = lado(ax, ay, bx, by, px, py), d2 = lado(bx, by, qx, qy, px, py), d3 = lado(qx, qy, ax, ay, px, py);
			const bool dentro = (d1 >= 0 && d2 >= 0 && d3 >= 0) || (d1 <= 0 && d2 <= 0 && d3 <= 0);
			if (dentro)
				Pixel(out, x, y, color);
		}
	}
	Texto(out, StrCat(etiqueta, " ", tiles), static_cast<int>(cx) - 50, static_cast<int>(cy) + 16, 100, UiFlags::ColorWhitegold | UiFlags::AlignCenter);
}

} // namespace

// ─────────────────────────── API pública ───────────────────────────

bool SurvivorActivo()
{
	return SurvivorModoElegido && !gbIsMultiplayer;
}

void SurvivorNuevoHeroe()
{
	E = {};
}

void SurvivorNuevaPartida()
{
	if (!SurvivorActivo())
		return;
	E.pisos = {};
	E.recompensas = 0;
	ventana = Ventana::Ninguna;
}

std::string SurvivorSerializar()
{
	std::string s;
	auto pon = [&](const void *p, size_t n) { s.append(static_cast<const char *>(p), n); };
	s.push_back(static_cast<char>(VersionGuardado));
	s.push_back(static_cast<char>(NumSkillsDef));
	pon(E.nivel.data(), E.nivel.size());
	for (bool b : E.evo)
		s.push_back(b ? 1 : 0);
	pon(E.stat.data(), E.stat.size());
	pon(&E.puntos, sizeof(E.puntos));
	pon(&E.cartas, sizeof(E.cartas));
	pon(&E.reliquias, sizeof(E.reliquias));
	s.push_back(static_cast<char>(E.numSinergias));
	for (const Sinergia &x : E.sinergias) {
		s.push_back(static_cast<char>(x.a));
		s.push_back(static_cast<char>(x.b));
	}
	for (const Piso &p : E.pisos) {
		pon(&p.ticks, sizeof(p.ticks));
		s.push_back(static_cast<char>(p.estado));
		s.push_back(static_cast<char>(p.anomalia));
		pon(&p.jefe, sizeof(p.jefe));
		s.push_back(static_cast<char>(p.oleada));
		pon(&p.muertesOleada, sizeof(p.muertesOleada));
	}
	pon(&E.muertes, sizeof(E.muertes));
	s.push_back(static_cast<char>(E.recompensas));
	return s;
}

void SurvivorDeserializar(const std::byte *datos, size_t largo)
{
	E = {};
	size_t i = 0;
	auto toma = [&](void *p, size_t n) {
		if (i + n > largo)
			return false;
		std::memcpy(p, datos + i, n);
		i += n;
		return true;
	};
	uint8_t version = 0;
	if (datos == nullptr || !toma(&version, 1) || (version != 1 && version != VersionGuardado))
		return; // héroe nuevo o archivo desconocido: se reinicia
	uint8_t numSkills = NumSkillsV1;
	if (version >= 2 && !toma(&numSkills, 1))
		return;
	if (numSkills > NumSkillsDef)
		return;
	Estado t;
	bool ok = toma(t.nivel.data(), numSkills);
	for (int s = 0; s < numSkills; s++) {
		uint8_t v = 0;
		ok = ok && toma(&v, 1);
		t.evo[s] = v != 0;
	}
	ok = ok && toma(t.stat.data(), t.stat.size()) && toma(&t.puntos, sizeof(t.puntos)) && toma(&t.cartas, sizeof(t.cartas))
	    && toma(&t.reliquias, sizeof(t.reliquias)) && toma(&t.numSinergias, 1);
	for (Sinergia &x : t.sinergias)
		ok = ok && toma(&x.a, 1) && toma(&x.b, 1);
	for (Piso &p : t.pisos) {
		ok = ok && toma(&p.ticks, sizeof(p.ticks)) && toma(&p.estado, 1) && toma(&p.anomalia, 1) && toma(&p.jefe, sizeof(p.jefe));
		if (version >= 2)
			ok = ok && toma(&p.oleada, 1) && toma(&p.muertesOleada, sizeof(p.muertesOleada));
	}
	ok = ok && toma(&t.muertes, sizeof(t.muertes)) && toma(&t.recompensas, 1);
	if (!ok)
		return;
	t.numSinergias = std::min<uint8_t>(t.numSinergias, MaxSinergias);
	for (Sinergia &x : t.sinergias) {
		x.a = std::min<uint8_t>(x.a, NumSkillsDef - 1);
		x.b = std::min<uint8_t>(x.b, NumSkillsDef - 1);
	}
	for (uint8_t &n : t.nivel)
		n = std::min<uint8_t>(n, 5);
	for (int s = 0; s < NumStats; s++)
		t.stat[s] = std::min(t.stat[s], Stats[s].max);
	for (Piso &p : t.pisos) {
		p.oleada = std::min<uint8_t>(p.oleada, OleadasPorPiso);
		if (p.estado > PisoLimpio)
			p.estado = Sobreviviendo;
	}
	t.iniciado = true;
	E = t;
}

std::expected<void, std::string> SurvivorTiposDeNivel()
{
	if (!SurvivorActivo())
		return {};
	Piso *piso = PisoActual();
	if (piso == nullptr)
		return {};
	// El tipo del jefe se carga aunque el piso ya esté limpio: así el orden de tipos del nivel no cambia
	// entre visitas y los monstruos guardados del piso se restauran con su tipo correcto.
	if (piso->estado == Sobreviviendo && piso->jefe < 0) {
		// El jefe de cada brecha es un único de pisos más profundos, fijo para ese piso en esta partida.
		const std::vector<UniqueMonsterType> lista = CandidatosJefe(currlevel);
		if (!lista.empty())
			piso->jefe = static_cast<int16_t>(lista[(currlevel * 7 + E.muertes) % lista.size()]);
	}
	if (piso->jefe >= 0 && LevelMonsterTypeCount < MaxLvlMTypes) {
		const std::expected<size_t, std::string> r = AddMonsterType(static_cast<UniqueMonsterType>(piso->jefe), PLACE_UNIQUE);
		if (!r)
			return std::unexpected(r.error());
	} else if (piso->jefe >= 0) {
		piso->jefe = -1;
	}
	return {};
}

void SurvivorAlEntrarNivel()
{
	CargarAjustes();
	deOleada.reset();
	jefeMonstruo = -1;
	esperaOleada = 3 * TicksPorSegundo;
	descansoOleada = 0;
	furiaTicks = 0;
	vendavalPulsos = 0;
	ecoRegistrado = false;
	if (!SurvivorActivo())
		return;
	IniciarSiHaceFalta(*MyPlayer);
	CalcPlrInv(*MyPlayer, true);
	Piso *piso = PisoActual();
	if (piso != nullptr && piso->estado == Sobreviviendo)
		descansoOleada = Aj("inicio_de_piso_s") * TicksPorSegundo + 1; // al llegar: unos segundos y empieza la oleada
	if (piso != nullptr && piso->estado == BrechaAbierta) {
		// Volviste a un piso con la brecha abierta: busca al jefe vivo; si ya no está, la brecha se da por cerrada.
		for (size_t i = 0; i < ActiveMonsterCount; i++) {
			const Monster &m = Monsters[ActiveMonsters[i]];
			if (piso->jefe >= 0 && m.uniqueType == static_cast<UniqueMonsterType>(piso->jefe) && m.hitPoints > 0)
				jefeMonstruo = static_cast<int>(m.getId());
		}
		if (jefeMonstruo < 0) {
			piso->estado = PisoLimpio;
			E.recompensas++;
		}
	}
	if (E.recompensas > 0 || E.cartas > 0)
		AbrirSiguienteVentana(*MyPlayer);
}

void SurvivorTick()
{
	if (SurvivorActivo() && MyPlayer != nullptr && MyPlayerIsDead && !ecoRegistrado && MyPlayer->getCharacterLevel() >= 3) {
		GuardarEco(*MyPlayer); // tu héroe caído volverá como eco en una brecha
		ecoRegistrado = true;
	}
	if (!SurvivorActivo() || MyPlayer == nullptr || ventana != Ventana::Ninguna)
		return;
	Player &player = *MyPlayer;
	if (leveltype == DTYPE_TOWN || player.hasNoLife() || MyPlayerIsDead)
		return;
	IniciarSiHaceFalta(player);

	// Regeneración por la estadística Vida
	if (E.stat[Vida] > 0 && ++tickRegen >= TicksPorSegundo) {
		tickRegen = 0;
		if (player._pHitPoints < player._pMaxHP) {
			const Fixed26_6 antes = player._pHitPoints;
			player._pHitPoints = std::min(player._pHitPoints + Fixed26_6::fromRaw(E.stat[Vida] * 10), player._pMaxHP);
			player._pHPBase += player._pHitPoints - antes;
			RedrawComponent(PanelDrawComponent::Health);
		}
	}

	// Skills automáticas
	for (int s = 0; s < NumSkillsDef; s++) {
		if (E.nivel[s] == 0)
			continue;
		if (esperaSkill[s] > 0) {
			esperaSkill[s]--;
			continue;
		}
		esperaSkill[s] = UsarSkill(player, s) ? EsperaDe(s) : TicksPorSegundo / 4;
	}
	if (E.numSinergias > 0 && --esperaSinergia <= 0) {
		esperaSinergia = 4 * TicksPorSegundo;
		for (int i = 0; i < E.numSinergias; i++) {
			UsarSkill(player, E.sinergias[i].a);
			UsarSkill(player, E.sinergias[i].b);
		}
	}

	AutoAtaque(player);
	ProcesarDefinitiva(player);

	Piso *piso = PisoActual();
	if (piso == nullptr)
		return;

	if (++tickCaza >= TicksPorSegundo) {
		tickCaza = 0;
		Cazar(player);
	}

	piso->ticks++;
	if (piso->estado == Sobreviviendo) {
		if (descansoOleada > 0) {
			if (--descansoOleada == 0)
				Mensaje(StrCat("¡Oleada ", piso->oleada + 1, " de ", OleadasPorPiso, "!"), UiFlags::ColorRed);
			return;
		}
		if (piso->oleada >= OleadasPorPiso) {
			AbrirBrecha(player, *piso); // si no hay hueco libre se reintenta en el siguiente tick
			return;
		}
		if (piso->muertesOleada >= MetaOleada(piso->oleada)) {
			piso->muertesOleada = 0;
			if (++piso->oleada < OleadasPorPiso) {
				descansoOleada = Aj("descanso_entre_oleadas_s") * TicksPorSegundo + 1;
				Mensaje("Oleada superada. Respira...", UiFlags::ColorGold);
			}
			return;
		}
	} else if (piso->estado == BrechaAbierta && jefeMonstruo >= 0) {
		const Monster &jefe = Monsters[jefeMonstruo];
		if (jefe.hitPoints <= 0 || jefe.mode == MonsterMode::Death) {
			piso->estado = PisoLimpio;
			jefeMonstruo = -1;
			E.recompensas++;
			if (brechaEco) {
				legadoPendiente = SkillPropia(static_cast<HeroClass>(eco.clase));
				BorrarEco();
				brechaEco = false;
			}
			Mensaje("Brecha cerrada. Las escaleras se abren.", UiFlags::ColorGold);
			if (gbIsHellfire && currlevel == 8)
				Mensaje("¡La Colmena se abrió en Tristram!", UiFlags::ColorOrange);
			else if (gbIsHellfire && currlevel == 12)
				Mensaje("¡La Cripta se abrió en Tristram!", UiFlags::ColorOrange);
			AbrirSiguienteVentana(player);
			return;
		}
		// Invasión (de Brechas): si tardas demasiado, el jefe llama refuerzos y se enfurece.
		if (++ticksBrecha == TicksInvasion && !invadida) {
			invadida = true;
			piso->anomalia = Horda;
			Monster &j = Monsters[jefeMonstruo];
			j.hitPoints = j.maxHitPoints;
			j.minDamage = static_cast<uint8_t>(std::min(255, j.minDamage * 3 / 2));
			j.maxDamage = static_cast<uint8_t>(std::min(255, j.maxDamage * 3 / 2));
			Mensaje("¡Invasión! El jefe se cura y llama refuerzos.", UiFlags::ColorRed);
		}
	}

	// Con el piso limpio ya no salen monstruos: toca seguir la flecha a las escaleras.
	if (piso->estado != PisoLimpio && --esperaOleada <= 0) {
		esperaOleada = std::max(Aj("espera_minima_ticks"), Aj("espera_oleada_ticks") - currlevel * Aj("espera_menos_por_piso") - piso->oleada * Aj("espera_menos_por_oleada"));
		SoltarOleada(player, *piso);
	}
}

void SurvivorAlSubirNivel(Player &player)
{
	if (!SurvivorActivo() || &player != MyPlayer)
		return;
	IniciarSiHaceFalta(player);
	// Las estadísticas de Diablo suben solas según la clase (para seguir usando el equipo del juego).
	struct Reparto {
		CharacterAttribute a;
		int n;
	};
	std::array<Reparto, 3> reparto { { { CharacterAttribute::Strength, 3 }, { CharacterAttribute::Dexterity, 1 }, { CharacterAttribute::Vitality, 1 } } };
	switch (player._pClass) {
	case HeroClass::Rogue:
	case HeroClass::Bard:
		reparto = { { { CharacterAttribute::Dexterity, 3 }, { CharacterAttribute::Strength, 1 }, { CharacterAttribute::Magic, 1 } } };
		break;
	case HeroClass::Sorcerer:
		reparto = { { { CharacterAttribute::Magic, 3 }, { CharacterAttribute::Vitality, 1 }, { CharacterAttribute::Dexterity, 1 } } };
		break;
	case HeroClass::Monk:
		reparto = { { { CharacterAttribute::Dexterity, 2 }, { CharacterAttribute::Strength, 2 }, { CharacterAttribute::Magic, 1 } } };
		break;
	default:
		break;
	}
	int pts = player._pStatPts;
	for (int vuelta = 0; vuelta < 3 && pts > 0; vuelta++) {
		for (const Reparto &r : reparto) {
			const int n = std::min(pts, r.n);
			const int antes = player.GetBaseAttributeValue(r.a);
			switch (r.a) {
			case CharacterAttribute::Strength: ModifyPlrStr(player, n); break;
			case CharacterAttribute::Magic: ModifyPlrMag(player, n); break;
			case CharacterAttribute::Dexterity: ModifyPlrDex(player, n); break;
			case CharacterAttribute::Vitality: ModifyPlrVit(player, n); break;
			}
			pts -= player.GetBaseAttributeValue(r.a) - antes;
			if (pts <= 0)
				break;
		}
	}
	player._pStatPts = 0;
	E.cartas++;
	E.puntos += 3;
	Mensaje("¡Subiste de nivel! Elige una skill y reparte 3 puntos.", UiFlags::ColorGold);
	if (ventana == Ventana::Ninguna)
		AbrirSiguienteVentana(player);
}

void SurvivorAlMorirMonstruo(Monster &monster, bool sendmsg)
{
	const size_t id = monster.getId();
	const bool oleada = id < deOleada.size() && deOleada.test(id);
	if (id < deOleada.size())
		deOleada.reset(id);
	if (!SurvivorActivo() || monster.isPlayerMinion())
		return;
	E.muertes++;
	if (cargaDefinitiva < CargaDefinitiva && ++cargaDefinitiva == CargaDefinitiva)
		Mensaje(StrCat("¡", NombreDefinitiva(MyPlayer->_pClass), " lista! Pulsa E o toca su botón."), UiFlags::ColorOrange);
	if (Piso *piso = PisoActual(); piso != nullptr && piso->estado == Sobreviviendo && descansoOleada == 0)
		piso->muertesOleada++;
	Player &player = *MyPlayer;
	if (TieneReliquia(Caliz) && ++contadorCaliz >= 15) {
		contadorCaliz = 0;
		CurarPct(player, 8);
	}
	if (oleada && Rnd(100) < E.stat[Suerte] * Aj("suerte_por_punto"))
		SpawnItem(monster, monster.position.tile, sendmsg);
}

bool SurvivorPermiteBotin(const Monster &monster)
{
	// Los monstruos de las oleadas sueltan menos para no tapizar el suelo de objetos.
	const size_t id = monster.getId();
	if (!SurvivorActivo() || id >= deOleada.size() || !deOleada.test(id))
		return true;
	return Rnd(100) < Aj("botin_oleada");
}

void SurvivorMarcarArranque()
{
	const std::string dir = StrCat(paths::PrefPath(), "actualizacion");
	if (!DirectoryExists(dir.c_str()))
		return;
	if (FILE *f = OpenFile(StrCat(dir, DIRECTORY_SEPARATOR_STR, "arranco.txt").c_str(), "wb")) {
		std::fputs("ok\n", f);
		std::fclose(f);
	}
}

int SurvivorAjuste(std::string_view clave)
{
	CargarAjustes();
	return Aj(clave);
}

bool SurvivorDefinitiva()
{
	return SurvivorActivo() && ventana == Ventana::Ninguna && MyPlayer != nullptr && LanzarDefinitiva(*MyPlayer);
}

bool SurvivorZonaAbierta(int tipoDungeon)
{
	if (!SurvivorActivo())
		return false;
	// Al limpiar el último piso de cada zona se abre su atajo en Tristram (y en Hellfire la Colmena y la Cripta).
	switch (static_cast<dungeon_type>(tipoDungeon)) {
	case DTYPE_CATACOMBS: return E.pisos[4].estado == PisoLimpio;
	case DTYPE_CAVES: return E.pisos[8].estado == PisoLimpio;
	case DTYPE_HELL: return E.pisos[12].estado == PisoLimpio;
	case DTYPE_NEST: return gbIsHellfire && E.pisos[8].estado == PisoLimpio;
	case DTYPE_CRYPT: return gbIsHellfire && E.pisos[12].estado == PisoLimpio;
	default: return false;
	}
}

bool SurvivorSinMonstruosIniciales()
{
	return SurvivorActivo() && PisoActual() != nullptr;
}

bool SurvivorPuedeBajar()
{
	if (!SurvivorActivo())
		return true;
	const Piso *piso = PisoActual();
	if (piso == nullptr || piso->estado == PisoLimpio)
		return true;
	Mensaje(piso->estado == BrechaAbierta ? "Cierra la brecha antes de bajar." : "Supera las oleadas antes de bajar.", UiFlags::ColorRed);
	return false;
}

int SurvivorEscalarDano(const Player &player, const Monster &monster, int dano)
{
	if (!SurvivorActivo() || &player != MyPlayer)
		return dano;
	int pct = 100 + 5 * E.stat[Poder];
	if (monster.isUnique() && TieneReliquia(Espejo))
		pct += 25;
	return static_cast<int>(static_cast<int64_t>(dano) * pct / 100);
}

int SurvivorPasosCaminar(const Player &player)
{
	if (!SurvivorActivo() || &player != MyPlayer)
		return 0;
	return E.stat[Velocidad];
}

void SurvivorBonosObjetos(const Player &player, int &vida, int &armadura, int &danoPct, int &resFuego, int &resRayo, int &resMagia)
{
	if (!SurvivorActivo() || &player != MyPlayer)
		return;
	vida += 8 * E.stat[Vida] + (TieneReliquia(Corazon) ? 40 : 0);
	armadura += 3 * E.stat[Armadura] + (TieneReliquia(Ancla) ? 15 : 0);
	danoPct += 5 * E.stat[Poder];
	const int res = 2 * E.stat[Armadura] + (TieneReliquia(Ancla) ? 10 : 0);
	resFuego += res;
	resRayo += res;
	resMagia += res;
}

// ─────────────────────────── Interfaz ───────────────────────────

bool SurvivorBloqueaJuego()
{
	return SurvivorActivo() && (ventana != Ventana::Ninguna || EditorActivo());
}

bool SurvivorUIActiva()
{
	return SurvivorBloqueaJuego();
}

void SurvivorDibujarHUD(const Surface &out)
{
	if (!SurvivorActivo() || MyPlayer == nullptr)
		return;
	const Player &player = *MyPlayer;
	IniciarSiHaceFalta(player);
	const Piso *piso = PisoActual();
	std::string linea1;
	UiFlags color = UiFlags::ColorWhitegold;
	int progreso = -1;
	int meta = 1;
	if (leveltype == DTYPE_TOWN) {
		linea1 = "Tristram · zona segura · baja a la catedral";
	} else if (piso == nullptr) {
		linea1 = "Guarida de la historia";
	} else if (piso->estado == Sobreviviendo) {
		if (descansoOleada > 0) {
			linea1 = StrCat("Piso ", currlevel, " · prepárate: oleada ", piso->oleada + 1, " de ", OleadasPorPiso);
		} else {
			linea1 = StrCat("Piso ", currlevel, " · Oleada ", piso->oleada + 1, " de ", OleadasPorPiso);
			meta = MetaOleada(piso->oleada);
			progreso = std::min<int>(piso->muertesOleada, meta);
		}
	} else if (piso->estado == BrechaAbierta) {
		linea1 = "¡Brecha! Vence al jefe";
		if (jefeMonstruo >= 0)
			linea1 = StrCat("¡Brecha! Vence a ", brechaEco ? StrCat("el eco de ", eco.nombre) : std::string(Monsters[jefeMonstruo].name()));
		if (!invadida && jefeMonstruo >= 0)
			StrAppend(linea1, " · ", (TicksInvasion - ticksBrecha) / TicksPorSegundo, " s");
		if (piso->anomalia != SinAnomalia)
			StrAppend(linea1, " (", NombreAnomalia[piso->anomalia], ")");
		color = UiFlags::ColorRed;
	} else {
		linea1 = currlevel >= 16 ? StrCat("Piso ", currlevel, " limpio") : StrCat("Piso ", currlevel, " limpio · sigue la flecha");
		color = UiFlags::ColorGold;
	}
	const int ancho = 250;
	if (!InterfazOculta(PiezaUI::Hud)) {
	// El cuadro se dibuja en su propia región para poder moverlo con el editor de interfaz.
	const Displacement dHud = InterfazDesplazamiento(PiezaUI::Hud);
	const Point origenHud { std::clamp(dHud.deltaX, 0, std::max(0, out.w() - ancho - 8)), std::clamp(dHud.deltaY, 0, std::max(0, out.h() - 70)) };
	const Surface hud = out.subregion(origenHud.x, origenHud.y, std::min(ancho + 8, out.w()), std::min(70, out.h()));
	InterfazRegistrarRect(PiezaUI::Hud, { origenHud + Displacement { 4, 4 }, { ancho, 62 } });
	DrawHalfTransparentRectTo(hud, 4, 4, ancho, 62);
	Texto(hud, linea1, 10, 8, ancho - 12, color);
	if (progreso >= 0) {
		// Barra de la oleada
		FillRect(hud, 10, 24, ancho - 70, 8, PAL16_GRAY + 12);
		FillRect(hud, 10, 24, (ancho - 70) * progreso / meta, 8, PAL8_RED + 2);
		Texto(hud, StrCat(progreso, "/", meta), ancho - 56, 21, 50, UiFlags::ColorWhite);
	} else {
		Texto(hud, StrCat("Muertes ", E.muertes, " · Reliquias ", std::popcount(E.reliquias)), 10, 22, ancho - 12, UiFlags::ColorWhite);
	}
	BotonSurvivor = { origenHud + Displacement { 10, 36 }, { ancho - 12, 13 } };
	Texto(hud, E.puntos > 0 ? StrCat("[V] Estadísticas · ", E.puntos, " puntos") : std::string("[V] Estadísticas"), 10, 36, ancho - 12,
	    E.puntos > 0 ? UiFlags::ColorGold : UiFlags::ColorBlue);
	// Definitiva
	BotonDefinitiva = { origenHud + Displacement { 10, 50 }, { ancho - 12, 13 } };
	FillRect(hud, 10, 52, 100, 8, PAL16_GRAY + 12);
	FillRect(hud, 10, 52, 100 * cargaDefinitiva / CargaDefinitiva, 8, cargaDefinitiva >= CargaDefinitiva ? PAL8_YELLOW : PAL8_BLUE + 2);
	Texto(hud, StrCat("[E] ", NombreDefinitiva(player._pClass), cargaDefinitiva >= CargaDefinitiva ? " ¡lista!" : ""), 116, 49, ancho - 122,
	    cargaDefinitiva >= CargaDefinitiva ? UiFlags::ColorOrange : UiFlags::ColorWhite);
	} else {
		InterfazRegistrarRect(PiezaUI::Hud, {});
		BotonSurvivor = {};
		BotonDefinitiva = {};
	}

	DibujarBotonesTactiles(out, player);

	// Skills arriba a la derecha (en móvil, debajo de los botones del menú táctil)
	if (!InterfazOculta(PiezaUI::Skills)) {
		const Displacement d = InterfazDesplazamiento(PiezaUI::Skills);
		const int x = std::clamp(out.w() - 184 + d.deltaX, 0, std::max(0, out.w() - 184));
		const int y0 = std::clamp(InicioListaSkills() + d.deltaY, 0, std::max(0, out.h() - 20));
		int y = y0;
		for (int s = 0; s < NumSkillsDef; s++) {
			if (E.nivel[s] == 0)
				continue;
			const std::string t = StrCat(E.evo[s] ? Skills[s].evo : Skills[s].nombre, " ", E.nivel[s]);
			Texto(out, t, x, y, 180, (E.evo[s] ? UiFlags::ColorOrange : UiFlags::ColorWhitegold) | UiFlags::AlignRight);
			y += 14;
		}
		for (int i = 0; i < E.numSinergias; i++) {
			Texto(out, NombreSinergia(E.sinergias[i].a, E.sinergias[i].b), x, y, 180, UiFlags::ColorBlue | UiFlags::AlignRight);
			y += 14;
		}
		InterfazRegistrarRect(PiezaUI::Skills, { { x, y0 }, { 184, std::max(14, y - y0) } });
	} else {
		InterfazRegistrarRect(PiezaUI::Skills, {});
	}

	if (ventana != Ventana::Ninguna)
		return;
	if (piso != nullptr) {
		DibujarFlecha(out, player, *piso);
	} else if (leveltype == DTYPE_TOWN) {
		Piso pueblo; // en Tristram la flecha lleva a la entrada de la catedral
		pueblo.estado = PisoLimpio;
		DibujarFlecha(out, player, pueblo);
	}
}

void SurvivorDibujarVentana(const Surface &out)
{
	if (!SurvivorUIActiva())
		return;
	if (EditorActivo()) {
		EditorDibujar(out);
		return;
	}
	switch (ventana) {
	case Ventana::Cartas:
		DibujarCartas(out, StrCat("Nivel ", MyPlayer->getCharacterLevel(), " · Elige una skill"));
		break;
	case Ventana::Recompensa:
		DibujarCartas(out, "Recompensa de la brecha");
		break;
	case Ventana::Stats:
		DibujarStats(out);
		break;
	default:
		break;
	}
}

bool SurvivorUIPuntero(int tipo, Point posicion)
{
	return SurvivorActivo() && EditorPuntero(tipo, posicion);
}

bool SurvivorUIClick(Point posicion)
{
	if (!SurvivorActivo() || !gbRunGame)
		return false;
	if (EditorActivo())
		return EditorPuntero(0, posicion);
	if (ventana == Ventana::Ninguna && BotonesTactilesVisibles()) {
		const Circle def = InterfazBoton(PiezaUI::Definitiva);
		const Circle est = InterfazBoton(PiezaUI::Estadisticas);
		if (def.radius > 0 && def.contains(posicion)) {
			LanzarDefinitiva(*MyPlayer);
			return true;
		}
		if (est.radius > 0 && est.contains(posicion)) {
			ventana = Ventana::Stats;
			seleccion = 0;
			return true;
		}
	}
	if (ventana == Ventana::Ninguna) {
		if (Dentro(BotonSurvivor, posicion)) {
			ventana = Ventana::Stats;
			seleccion = 0;
			return true;
		}
		if (Dentro(BotonDefinitiva, posicion))
			return LanzarDefinitiva(*MyPlayer) || leveltype != DTYPE_TOWN;
		return false;
	}
	if (ventana == Ventana::Stats) {
		for (int s = 0; s < static_cast<int>(zonasStats.size()); s++)
			if (Dentro(zonasStats[s], posicion)) {
				seleccion = s;
				SubirStat(s);
			}
		if (Dentro(zonaListo, posicion))
			ventana = Ventana::Ninguna;
		if (Dentro(zonaEditar, posicion)) {
			ventana = Ventana::Ninguna;
			EditorAbrir();
		}
#if defined(__ANDROID__) && !defined(TERMUX)
		if (Dentro(zonaActualizar, posicion))
			AndroidBuscarActualizaciones();
#endif
		return true;
	}
	for (int i = 0; i < static_cast<int>(zonasCartas.size()); i++)
		if (Dentro(zonasCartas[i], posicion)) {
			Elegir(i);
			break;
		}
	return true;
}

void SurvivorUIBoton(ControllerButton boton)
{
	switch (boton) {
	case ControllerButton_BUTTON_DPAD_LEFT:
	case ControllerButton_BUTTON_DPAD_UP:
		MoverSeleccion(-1);
		break;
	case ControllerButton_BUTTON_DPAD_RIGHT:
	case ControllerButton_BUTTON_DPAD_DOWN:
		MoverSeleccion(1);
		break;
	case ControllerButton_BUTTON_A:
		ConfirmarSeleccion();
		break;
	case ControllerButton_BUTTON_B:
		if (ventana == Ventana::Stats)
			ventana = Ventana::Ninguna;
		break;
	default:
		break;
	}
}

bool SurvivorUITecla(int tecla)
{
	if (!SurvivorActivo())
		return false;
	if (EditorActivo()) {
		if (tecla == SDLK_ESCAPE || tecla == SDLK_RETURN)
			EditorCerrar();
		return true;
	}
	if (ventana == Ventana::Ninguna) {
		if (tecla == SDLK_V) {
			ventana = Ventana::Stats;
			seleccion = 0;
			return true;
		}
		if (tecla == SDLK_E)
			return LanzarDefinitiva(*MyPlayer);
		return false;
	}
	switch (tecla) {
	case SDLK_LEFT:
	case SDLK_UP:
		MoverSeleccion(-1);
		break;
	case SDLK_RIGHT:
	case SDLK_DOWN:
		MoverSeleccion(1);
		break;
	case SDLK_RETURN:
	case SDLK_KP_ENTER:
	case SDLK_SPACE:
		ConfirmarSeleccion();
		break;
	case SDLK_ESCAPE:
	case SDLK_V:
		if (ventana == Ventana::Stats)
			ventana = Ventana::Ninguna;
		break;
	default:
		if (tecla >= SDLK_1 && tecla <= SDLK_9) {
			const int i = tecla - SDLK_1;
			if (ventana == Ventana::Stats) {
				seleccion = std::min(i, NumStats - 1);
				SubirStat(i);
			} else {
				Elegir(i);
			}
		}
		break;
	}
	return true;
}

} // namespace devilution
