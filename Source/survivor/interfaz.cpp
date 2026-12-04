/**
 * @file survivor/interfaz.cpp
 *
 * Editor de interfaz al estilo de Brechas Survivor. Las piezas táctiles de DevilutionX (cruceta, botones de acción,
 * pociones y menú) se mueven cambiando sus áreas; las del HUD survivor leen su desplazamiento al dibujarse.
 */
#include "survivor/interfaz.hpp"

#include <algorithm>
#include <array>
#include <cstdio>
#include <string>
#include <string_view>

#include "engine/render/primitive_render.hpp"
#include "engine/render/text_render.hpp"
#include "engine/palette.h"
#include "utils/display.h"
#include "utils/file_util.h"
#include "utils/paths.h"
#include "utils/str_cat.hpp"

#ifndef USE_SDL1
#include "controls/touch/gamepad.h"
#endif

namespace devilution {

namespace {

constexpr int NumPiezas = static_cast<int>(PiezaUI::Num);

struct Pieza {
	const char *clave;
	const char *nombre;
	bool escalable;
	bool ocultable;
};

constexpr std::array<Pieza, NumPiezas> Piezas { {
	{ "cruceta", "Cruceta", true, true },
	{ "quieto", "Botón quieto", true, true },
	{ "primario", "Acción principal", true, true },
	{ "secundario", "Acción secundaria", true, true },
	{ "hechizo", "Hechizo", true, true },
	{ "cancelar", "Cancelar", true, true },
	{ "vida", "Poción de vida", true, true },
	{ "mana", "Poción de maná", true, true },
	{ "menu", "Menú (personaje, misiones, inventario, mapa)", true, true },
	{ "definitiva", "Botón de definitiva", true, true },
	{ "estadisticas", "Botón de estadísticas", true, true },
	{ "hud", "Cuadro del piso y oleadas", false, true },
	{ "skills", "Lista de skills", false, true },
} };

struct Config {
	int dx = 0;
	int dy = 0;
	int escala = 100; // %
	int alfa = 100;   // %
	bool oculto = false;
};

std::array<Config, NumPiezas> cfg {};
bool cargado = false;

// Posiciones de fábrica
std::array<Circle, NumPiezas> baseCirculo {};
Rectangle baseMenu {};
std::array<Rectangle, 4> baseMenuBotones {};
bool hayBase = false;

std::array<Rectangle, NumPiezas> rectHud {}; // lo que registran las piezas del HUD

bool editando = false;
int elegida = static_cast<int>(PiezaUI::Definitiva);
bool arrastrando = false;
Point inicioArrastre {};
Displacement inicioDesplazamiento {};

struct BotonBarra {
	const char *id;
	Rectangle rect;
};
std::array<BotonBarra, 7> barra {};

Config &C(PiezaUI p)
{
	return cfg[static_cast<size_t>(p)];
}

std::string Ruta()
{
	return StrCat(paths::PrefPath(), "survivor_interfaz.ini");
}

void Cargar()
{
	if (cargado)
		return;
	cargado = true;
	FILE *f = OpenFile(Ruta().c_str(), "rb");
	if (f == nullptr)
		return;
	char clave[32];
	int dx, dy, escala, alfa, oculto;
	while (std::fscanf(f, "%31s %d %d %d %d %d", clave, &dx, &dy, &escala, &alfa, &oculto) == 6) {
		for (int i = 0; i < NumPiezas; i++) {
			if (std::string_view(clave) != Piezas[i].clave)
				continue;
			cfg[i] = { std::clamp(dx, -4000, 4000), std::clamp(dy, -4000, 4000), std::clamp(escala, 40, 250), std::clamp(alfa, 20, 100), oculto != 0 };
		}
	}
	std::fclose(f);
}

void Guardar()
{
	FILE *f = OpenFile(Ruta().c_str(), "wb");
	if (f == nullptr)
		return;
	for (int i = 0; i < NumPiezas; i++)
		std::fprintf(f, "%s %d %d %d %d %d\n", Piezas[i].clave, cfg[i].dx, cfg[i].dy, cfg[i].escala, cfg[i].alfa, cfg[i].oculto ? 1 : 0);
	std::fclose(f);
}

Point DentroDePantalla(Point p)
{
	return { std::clamp(p.x, 0, gnScreenWidth - 1), std::clamp(p.y, 0, gnScreenHeight - 1) };
}

Circle CirculoAplicado(int i)
{
	const Config &c = cfg[i];
	Circle r = baseCirculo[i];
	r.position = DentroDePantalla(r.position + Displacement { c.dx, c.dy });
	r.radius = c.oculto ? 0 : r.radius * c.escala / 100;
	return r;
}

#ifndef USE_SDL1
Circle *AreaTactil(int i)
{
	VirtualGamepad &g = VirtualGamepadState;
	switch (static_cast<PiezaUI>(i)) {
	case PiezaUI::Cruceta: return &g.directionPad.area;
	case PiezaUI::Quieto: return &g.standButton.area;
	case PiezaUI::Primario: return &g.primaryActionButton.area;
	case PiezaUI::Secundario: return &g.secondaryActionButton.area;
	case PiezaUI::Hechizo: return &g.spellActionButton.area;
	case PiezaUI::Cancelar: return &g.cancelButton.area;
	case PiezaUI::PocionVida: return &g.healthButton.area;
	case PiezaUI::PocionMana: return &g.manaButton.area;
	default: return nullptr;
	}
}

std::array<Rectangle *, 4> BotonesMenu()
{
	VirtualMenuPanel &m = VirtualGamepadState.menuPanel;
	return { &m.charButton.area, &m.questsButton.area, &m.inventoryButton.area, &m.mapButton.area };
}
#endif

/** Aplica la configuración a las áreas táctiles reales de DevilutionX. */
void Aplicar()
{
	if (!hayBase)
		return;
#ifndef USE_SDL1
	for (int i = 0; i < NumPiezas; i++) {
		Circle *area = AreaTactil(i);
		if (area == nullptr)
			continue;
		*area = CirculoAplicado(i);
		if (static_cast<PiezaUI>(i) == PiezaUI::Cruceta)
			VirtualGamepadState.directionPad.position = area->position;
	}
	const Config &c = C(PiezaUI::Menu);
	const int s = c.oculto ? 0 : c.escala;
	const Point origen = baseMenu.position;
	const Point nuevoOrigen = origen + Displacement { c.dx, c.dy };
	auto escalar = [&](const Rectangle &r) {
		return Rectangle { nuevoOrigen + Displacement { (r.position.x - origen.x) * s / 100, (r.position.y - origen.y) * s / 100 },
			{ r.size.width * s / 100, r.size.height * s / 100 } };
	};
	VirtualGamepadState.menuPanel.area = escalar(baseMenu);
	std::array<Rectangle *, 4> botones = BotonesMenu();
	for (size_t b = 0; b < botones.size(); b++)
		*botones[b] = escalar(baseMenuBotones[b]);
#endif
}

Rectangle RectPieza(int i)
{
	const PiezaUI p = static_cast<PiezaUI>(i);
	if (p == PiezaUI::Hud || p == PiezaUI::Skills)
		return rectHud[i];
	if (p == PiezaUI::Menu) {
#ifndef USE_SDL1
		const Config &c = C(PiezaUI::Menu);
		return { baseMenu.position + Displacement { c.dx, c.dy }, { baseMenu.size.width * c.escala / 100, baseMenu.size.height * c.escala / 100 } };
#else
		return {};
#endif
	}
	Circle circ = baseCirculo[i];
	circ.position = DentroDePantalla(circ.position + Displacement { cfg[i].dx, cfg[i].dy });
	circ.radius = std::max(8, circ.radius * cfg[i].escala / 100);
	return { circ.position - Displacement { circ.radius, circ.radius }, { 2 * circ.radius, 2 * circ.radius } };
}

bool PiezaDisponible(int i)
{
	const PiezaUI p = static_cast<PiezaUI>(i);
	if (p == PiezaUI::Hud || p == PiezaUI::Skills)
		return rectHud[i].size.width > 0;
	return hayBase;
}

void Marco(const Surface &out, Rectangle r, uint8_t color)
{
	if (r.size.width <= 0 || r.size.height <= 0)
		return;
	DrawHorizontalLine(out, r.position, r.size.width, color);
	DrawHorizontalLine(out, r.position + Displacement { 0, r.size.height - 1 }, r.size.width, color);
	DrawVerticalLine(out, r.position, r.size.height, color);
	DrawVerticalLine(out, r.position + Displacement { r.size.width - 1, 0 }, r.size.height, color);
}

void Accion(std::string_view id)
{
	Config &c = cfg[elegida];
	const Pieza &p = Piezas[elegida];
	if (id == "menos" && p.escalable) {
		c.escala = std::max(40, c.escala - 10);
	} else if (id == "mas" && p.escalable) {
		c.escala = std::min(250, c.escala + 10);
	} else if (id == "alfa") {
		c.alfa = c.alfa <= 25 ? 100 : c.alfa - 25;
	} else if (id == "ocultar" && p.ocultable) {
		c.oculto = !c.oculto;
	} else if (id == "reiniciar") {
		c = {};
	} else if (id == "todo") {
		cfg = {};
	} else if (id == "listo") {
		EditorCerrar();
		return;
	}
	Aplicar();
	Guardar();
}

} // namespace

void InterfazTomarBase()
{
	Cargar();
	const int lado = std::min(gnScreenWidth, gnScreenHeight);
	int radio = lado / 20;
#ifndef USE_SDL1
	for (int i = 0; i < NumPiezas; i++) {
		if (Circle *area = AreaTactil(i))
			baseCirculo[i] = *area;
	}
	baseMenu = VirtualGamepadState.menuPanel.area;
	std::array<Rectangle *, 4> botones = BotonesMenu();
	for (size_t b = 0; b < botones.size(); b++)
		baseMenuBotones[b] = *botones[b];
	const Circle hechizo = VirtualGamepadState.spellActionButton.area;
	const Circle secundario = VirtualGamepadState.secondaryActionButton.area;
	radio = std::max(radio, hechizo.radius);
	// Los dos botones survivor van a la izquierda del grupo de acciones, uno sobre otro.
	baseCirculo[static_cast<size_t>(PiezaUI::Definitiva)] = { { hechizo.position.x - 3 * radio, secundario.position.y }, radio };
	baseCirculo[static_cast<size_t>(PiezaUI::Estadisticas)] = { { hechizo.position.x - 3 * radio, secundario.position.y - 5 * radio / 2 }, radio * 4 / 5 };
#else
	baseCirculo[static_cast<size_t>(PiezaUI::Definitiva)] = { { gnScreenWidth - 4 * radio, gnScreenHeight / 2 }, radio };
	baseCirculo[static_cast<size_t>(PiezaUI::Estadisticas)] = { { gnScreenWidth - 4 * radio, gnScreenHeight / 2 - 3 * radio }, radio };
#endif
	hayBase = true;
	Aplicar();
}

uint8_t InterfazAlfa(PiezaUI pieza)
{
	Cargar();
	const Config &c = C(pieza);
	if (c.oculto && !editando)
		return 0;
	return static_cast<uint8_t>(255 * c.alfa / 100);
}

bool InterfazOculta(PiezaUI pieza)
{
	Cargar();
	return C(pieza).oculto && !editando;
}

Displacement InterfazDesplazamiento(PiezaUI pieza)
{
	Cargar();
	return { C(pieza).dx, C(pieza).dy };
}

Circle InterfazBoton(PiezaUI pieza)
{
	Cargar();
	return CirculoAplicado(static_cast<int>(pieza));
}

void InterfazRegistrarRect(PiezaUI pieza, Rectangle rect)
{
	rectHud[static_cast<size_t>(pieza)] = rect;
}

bool EditorActivo()
{
	return editando;
}

void EditorAbrir()
{
	Cargar();
	editando = true;
	arrastrando = false;
}

void EditorCerrar()
{
	editando = false;
	arrastrando = false;
	Guardar();
	Aplicar();
}

bool EditorPuntero(int tipo, Point punto)
{
	if (!editando)
		return false;
	if (tipo == 0) {
		for (const BotonBarra &b : barra) {
			if (b.id != nullptr && b.rect.contains(punto)) {
				Accion(b.id);
				return true;
			}
		}
		// La pieza más chica que contenga el punto gana (así se puede elegir un botón encima de otro).
		int mejor = -1;
		int area = 0;
		for (int i = 0; i < NumPiezas; i++) {
			if (!PiezaDisponible(i))
				continue;
			const Rectangle r = RectPieza(i);
			if (!r.contains(punto))
				continue;
			const int a = r.size.width * r.size.height;
			if (mejor < 0 || a < area) {
				mejor = i;
				area = a;
			}
		}
		if (mejor >= 0) {
			elegida = mejor;
			arrastrando = true;
			inicioArrastre = punto;
			inicioDesplazamiento = { cfg[mejor].dx, cfg[mejor].dy };
		}
		return true;
	}
	if (tipo == 1 && arrastrando) {
		const Displacement d = punto - inicioArrastre;
		cfg[elegida].dx = inicioDesplazamiento.deltaX + d.deltaX;
		cfg[elegida].dy = inicioDesplazamiento.deltaY + d.deltaY;
		Aplicar();
		return true;
	}
	if (tipo == 2 && arrastrando) {
		arrastrando = false;
		Guardar();
	}
	return true;
}

void EditorDibujar(const Surface &out)
{
	if (!editando)
		return;
	for (int i = 0; i < NumPiezas; i++) {
		if (!PiezaDisponible(i))
			continue;
		const Rectangle r = RectPieza(i);
		const bool sel = i == elegida;
		Marco(out, r, sel ? PAL8_YELLOW : (cfg[i].oculto ? PAL8_RED : PAL16_GRAY + 4));
		if (cfg[i].oculto)
			DrawString(out, "oculto", Rectangle { r.position + Displacement { 2, 2 }, { std::max(r.size.width - 4, 40), 14 } },
			    { .flags = UiFlags::ColorRed | UiFlags::FontSize12 });
	}

	// Barra de herramientas arriba al centro
	const Config &c = cfg[elegida];
	const Pieza &p = Piezas[elegida];
	const int w = std::min(gnScreenWidth - 8, 620);
	const int x0 = (gnScreenWidth - w) / 2;
	const int y0 = 6;
	DrawHalfTransparentRectTo(out, x0, y0, w, 64);
	Marco(out, { { x0, y0 }, { w, 64 } }, PAL8_YELLOW);
	const std::string titulo = StrCat("Editar interfaz · ", p.nombre, " · ", c.escala, "% · opacidad ", c.alfa, "%");
	DrawString(out, titulo, Rectangle { { x0 + 4, y0 + 4 }, { w - 8, 14 } }, { .flags = UiFlags::ColorGold | UiFlags::FontSize12 | UiFlags::AlignCenter });
	DrawString(out, "Arrastra cualquier pieza con el dedo; toca una para elegirla.", Rectangle { { x0 + 4, y0 + 18 }, { w - 8, 14 } },
	    { .flags = UiFlags::ColorWhite | UiFlags::FontSize12 | UiFlags::AlignCenter });
	const std::array<std::pair<const char *, std::string>, 7> textos { {
	    { "menos", "-  Achicar" },
	    { "mas", "+  Agrandar" },
	    { "alfa", "Opacidad" },
	    { "ocultar", c.oculto ? "Mostrar" : "Ocultar" },
	    { "reiniciar", "Reiniciar" },
	    { "todo", "Todo de fábrica" },
	    { "listo", "Listo" },
	} };
	const int bw = (w - 8 - 6 * 4) / 7;
	for (size_t b = 0; b < textos.size(); b++) {
		const Rectangle r { { x0 + 4 + static_cast<int>(b) * (bw + 4), y0 + 36 }, { bw, 24 } };
		barra[b] = { textos[b].first, r };
		const bool activo = (textos[b].first != std::string_view("menos") && textos[b].first != std::string_view("mas")) || p.escalable;
		DrawHalfTransparentRectTo(out, r.position.x, r.position.y, r.size.width, r.size.height);
		Marco(out, r, std::string_view(textos[b].first) == "listo" ? PAL8_YELLOW : PAL16_GRAY + 6);
		DrawString(out, textos[b].second, Rectangle { r.position + Displacement { 2, 6 }, { r.size.width - 4, 14 } },
		    { .flags = (activo ? UiFlags::ColorWhitegold : UiFlags::ColorBlack) | UiFlags::FontSize12 | UiFlags::AlignCenter });
	}
}

} // namespace devilution
