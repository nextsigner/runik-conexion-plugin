// Prueba de los controladores USB en la PC, sin Qt ni Android:
//   g++ -std=c++17 -Wall -Wextra pruebas/chips_prueba.cpp -o /tmp/p && /tmp/p
#include "../src/chips.h"
#include <cstdio>
#include <vector>
using namespace Chips;

static int fallas = 0;
#define VER(x) do { if (!(x)) { std::printf("FALLA línea %d: %s\n", __LINE__, #x); ++fallas; } } while (0)

struct Pedido { int t, p, v, i; std::vector<uint8_t> d; };

int main()
{
    int v, i;
    // Valores publicados por FTDI
    VER(ftdiBaudios(9600, false, &v, &i) && v == 0x4138 && i == 0);
    VER(ftdiBaudios(57600, false, &v, &i) && v == 0xc034 && i == 0);
    VER(ftdiBaudios(115200, false, &v, &i) && v == 0x001a && i == 0);
    VER(ftdiBaudios(115200, true, &v, &i) && v == 0x001a && i == 1);
    VER(ftdiBaudios(3000000, false, &v, &i) && v == 0);
    VER(!ftdiBaudios(4000000, false, &v, &i) && !ftdiBaudios(0, false, &v, &i));
    // CH340: la velocidad que resulta tiene que quedar a menos de 1 %
    for (int b : {1200, 2400, 9600, 19200, 38400, 57600, 115200, 230400, 460800, 921600}) {
        int a, c;
        VER(ch34xBaudios(b, &a, &c));
        static const double reloj[4] = {1532620800.0 / 512, 1532620800.0 / 64, 1532620800.0 / 8, 1532620800.0};
        const int factor = 0x10000 - ((a & 0xff00) | c);
        const double real = ((a & 7) == 7 ? 12000000.0 : reloj[a & 3]) / ((a & 7) == 7 ? 0x10000 / 256 - (a >> 8) : factor);
        VER(real > b * 0.985 && real < b * 1.015);
    }
    // Orden y contenido de los pedidos
    std::vector<Pedido> ps;
    Control u = [&](int t, int p, int va, int in, uint8_t *d, int n) {
        ps.push_back({t, p, va, in, d ? std::vector<uint8_t>(d, d + n) : std::vector<uint8_t>()});
        return n;
    };
    Formato f;
    VER(!iniciar(Cdc, u, 0, f, false, true, true) && ps.size() == 2);
    VER((ps[0].d == std::vector<uint8_t>{0x00, 0xc2, 0x01, 0x00, 0, 0, 8}));
    VER(ps[1].p == 0x22 && ps[1].v == 3);
    ps.clear();
    VER(leerFormato("7E2", &f) && !iniciar(Cp210x, u, 0, f, false, true, false));
    VER(ps[2].p == 3 && ps[2].v == 0x0722 && ps[3].v == 0x0301);
    ps.clear();
    VER(!iniciar(Ftdi, u, 0, f, false, true, true) && ps[2].v == 0x1207 && ps[4].v == 0x0303);
    ps.clear();
    VER(leerFormato("8N1", &f) && !iniciar(Ch34x, u, 0, f, false, true, true));
    VER(ps.back().p == 0xa4 && ps.back().v == 0xff9f);
    VER(iniciar(Ninguno, u, 0, f, false, true, true) != nullptr);
    Control malo = [](int, int, int, int, uint8_t *, int) { return -1; };
    for (Chip c : {Ch34x, Cp210x, Ftdi}) VER(iniciar(c, malo, 0, f, false, true, true) != nullptr);
    VER(!leerFormato("9N1", &f) && !leerFormato("8X1", &f) && !leerFormato("8N", &f) && !leerFormato("8N15", &f) && !leerFormato("", &f));
    // Estado de FTDI, con paquetes de 4
    uint8_t d[] = {1, 96, 'h', 'o', 1, 96, 'l', 'a', 1, 96, '!'};
    VER(sacarEstadoFtdi(d, 11, 4) == 5 && d[0] == 'h' && d[2] == 'l' && d[4] == '!');
    uint8_t e[] = {1, 96};
    VER(sacarEstadoFtdi(e, 2, 64) == 0 && sacarEstadoFtdi(e, 1, 64) == 0);
    std::printf(fallas ? "%d fallas\n" : "Todo bien\n", fallas);
    return fallas != 0;
}
