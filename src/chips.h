#ifndef CONEXION_CHIPS_H
#define CONEXION_CHIPS_H

#include <cstdint>
#include <functional>

// Cómo se configura cada chip USB-serie. No usa Qt ni Android, así se puede probar en la PC:
// ver pruebas/chips_prueba.cpp

namespace Chips {

enum Chip {
    Ninguno,
    Cdc,       // estándar: Arduino Uno/Leonardo, Raspberry Pi Pico, ESP32-S2/S3/C3, CH9102
    Ch34x,     // CH340 y CH341: clones de Arduino, muchos ESP8266
    Cp210x,    // CP2102, CP2104: muchos ESP32
    Ftdi,      // FT232, FT2232, FT231X
    Impresora  // impresoras de tickets: datos directos, sin velocidad
};

// Pedido de control USB: (tipo, pedido, valor, índice, datos, largo) -> bytes, o negativo si falló
using Control = std::function<int(int, int, int, int, uint8_t *, int)>;

struct Formato
{
    int baudios = 115200;
    int bits = 8;          // 5 a 8
    char paridad = 'N';    // N, E (par) u O (impar)
    int parada = 1;        // 1 o 2
};

// Según fabricante y producto. Los CDC se reconocen por la clase de su interfaz, no por el número.
inline Chip reconocer(int vid, int pid)
{
    if (vid == 0x1a86 && (pid == 0x7523 || pid == 0x5523 || pid == 0x7522))
        return Ch34x;
    if (vid == 0x10c4 && (pid == 0xea60 || pid == 0xea70 || pid == 0xea71 || pid == 0xea61 || pid == 0xea63))
        return Cp210x;
    if (vid == 0x0403 && (pid == 0x6001 || pid == 0x6010 || pid == 0x6011 || pid == 0x6014 || pid == 0x6015))
        return Ftdi;
    return Ninguno;
}

inline const char *nombre(Chip c)
{
    switch (c) {
    case Cdc: return "CDC";
    case Ch34x: return "CH340";
    case Cp210x: return "CP210x";
    case Ftdi: return "FTDI";
    case Impresora: return "impresora";
    default: return "";
    }
}

inline bool leerFormato(const char *t, Formato *f)   // "8N1"
{
    if (!t || t[0] < '5' || t[0] > '8' || (t[1] != 'N' && t[1] != 'E' && t[1] != 'O')
        || (t[2] != '1' && t[2] != '2') || t[3] != '\0')
        return false;
    f->bits = t[0] - '0';
    f->paridad = t[1];
    f->parada = t[2] - '0';
    return true;
}

inline bool ch34xBaudios(int baudios, int *valor1, int *valor2)
{
    if (baudios <= 0)
        return false;
    long factor;
    int divisor;
    if (baudios == 921600) {
        divisor = 7;
        factor = 0xf300;
    } else {
        factor = 1532620800L / baudios;
        divisor = 3;
        while (factor > 0xfff0 && divisor > 0) {
            factor >>= 3;
            --divisor;
        }
        if (factor > 0xfff0 || factor == 0)
            return false;
        factor = 0x10000 - factor;
    }
    *valor1 = int(factor & 0xff00) | divisor | 0x80;
    *valor2 = int(factor & 0xff);
    return true;
}

// conPuerto: los FTDI de varios puertos y el FT232H llevan el puerto en el índice
inline bool ftdiBaudios(int baudios, bool conPuerto, int *valor, int *indice)
{
    if (baudios <= 0 || baudios > 3500000)
        return false;
    int divisor, resto = 0;
    if (baudios >= 2500000) {
        divisor = 0;
    } else if (baudios >= 1750000) {
        divisor = 1;
    } else {
        divisor = (48000000 / baudios + 1) >> 1;
        resto = divisor & 7;
        divisor >>= 3;
        if (divisor > 0x3fff)
            return false;
    }
    static const int altos[8] = {0, 0xc000, 0x8000, 0, 0x4000, 0x4000, 0x8000, 0xc000};
    static const int extra[8] = {0, 0, 0, 1, 0, 1, 1, 1};
    *valor = divisor | altos[resto];
    *indice = conPuerto ? (extra[resto] << 8) | 1 : extra[resto];
    return true;
}

// Líneas DTR y RTS, siempre en un solo pedido: en las placas ESP32, prenderlas de a una las reinicia
inline bool lineas(Chip c, const Control &u, int interfaz, bool dtr, bool rts)
{
    switch (c) {
    case Cdc:
        // Algunos CDC no las tienen y contestan con error: no es grave
        u(0x21, 0x22, (dtr ? 1 : 0) | (rts ? 2 : 0), interfaz, nullptr, 0);
        return true;
    case Ch34x:
        return u(0x40, 0xa4, ~((dtr ? 0x20 : 0) | (rts ? 0x40 : 0)) & 0xffff, 0, nullptr, 0) >= 0;
    case Cp210x:
        return u(0x41, 0x07, 0x0300 | (dtr ? 1 : 0) | (rts ? 2 : 0), interfaz, nullptr, 0) >= 0;
    case Ftdi:
        return u(0x40, 1, 0x0300 | (dtr ? 1 : 0) | (rts ? 2 : 0), 1, nullptr, 0) >= 0;
    default:
        return true;
    }
}

// Prepara el chip. Devuelve nullptr si salió bien, o el motivo.
inline const char *iniciar(Chip c, const Control &u, int interfaz, const Formato &f,
                           bool ftdiConPuerto, bool dtr, bool rts)
{
    static const char velocidad[] = "El chip no admite esa velocidad";
    static const char noResponde[] = "El aparato no respondió a la configuración";
    const int par = f.paridad == 'O' ? 1 : f.paridad == 'E' ? 2 : 0;

    switch (c) {
    case Cdc: {
        const uint32_t b = uint32_t(f.baudios);
        uint8_t d[7] = {uint8_t(b), uint8_t(b >> 8), uint8_t(b >> 16), uint8_t(b >> 24),
                        uint8_t(f.parada == 2 ? 2 : 0), uint8_t(par), uint8_t(f.bits)};
        u(0x21, 0x20, 0, interfaz, d, 7);   // los USB nativos pueden ignorarla
        break;
    }
    case Ch34x: {
        int v1, v2;
        if (!ch34xBaudios(f.baudios, &v1, &v2))
            return velocidad;
        int lcr = 0xc0 | (f.bits - 5);
        if (par)
            lcr |= par == 1 ? 0x08 : 0x18;
        if (f.parada == 2)
            lcr |= 0x04;
        uint8_t r[2] = {0, 0};
        if (u(0xc0, 0x5f, 0, 0, r, 2) < 0 || u(0x40, 0xa1, 0, 0, nullptr, 0) < 0)
            return noResponde;
        u(0x40, 0x9a, 0x1312, v1, nullptr, 0);
        u(0x40, 0x9a, 0x0f2c, v2, nullptr, 0);
        u(0xc0, 0x95, 0x2518, 0, r, 2);
        if (u(0x40, 0x9a, 0x2518, lcr, nullptr, 0) < 0)
            return noResponde;
        u(0xc0, 0x95, 0x0706, 0, r, 2);
        if (u(0x40, 0xa1, 0x501f, 0xd90a, nullptr, 0) < 0)
            return noResponde;
        // El pedido anterior cambia la velocidad: se vuelve a poner
        if (u(0x40, 0x9a, 0x1312, v1, nullptr, 0) < 0 || u(0x40, 0x9a, 0x0f2c, v2, nullptr, 0) < 0
            || u(0x40, 0x9a, 0x2518, lcr, nullptr, 0) < 0)
            return noResponde;
        break;
    }
    case Cp210x: {
        const uint32_t b = uint32_t(f.baudios);
        uint8_t d[4] = {uint8_t(b), uint8_t(b >> 8), uint8_t(b >> 16), uint8_t(b >> 24)};
        if (u(0x41, 0x00, 1, interfaz, nullptr, 0) < 0)
            return noResponde;
        if (u(0x41, 0x1e, 0, interfaz, d, 4) < 0)
            return velocidad;
        if (u(0x41, 0x03, (f.bits << 8) | (par << 4) | (f.parada == 2 ? 2 : 0), interfaz, nullptr, 0) < 0)
            return noResponde;
        break;
    }
    case Ftdi: {
        int v, i;
        if (f.bits < 7)
            return "El chip FTDI solo admite 7 u 8 bits";
        if (!ftdiBaudios(f.baudios, ftdiConPuerto, &v, &i))
            return velocidad;
        if (u(0x40, 0, 0, 1, nullptr, 0) < 0            // reinicio
            || u(0x40, 3, v, i, nullptr, 0) < 0         // velocidad
            || u(0x40, 4, f.bits | (par << 8) | (f.parada == 2 ? 0x1000 : 0), 1, nullptr, 0) < 0
            || u(0x40, 2, 0, 1, nullptr, 0) < 0)        // sin control de flujo
            return noResponde;
        break;
    }
    case Impresora:
        break;
    default:
        return "El plugin no conoce este aparato USB";
    }
    return lineas(c, u, interfaz, dtr, rts) ? nullptr : noResponde;
}

// FTDI antepone 2 bytes de estado a cada paquete. Los saca en el lugar y devuelve el largo nuevo.
inline int sacarEstadoFtdi(uint8_t *d, int largo, int paquete)
{
    int n = 0;
    for (int i = 0; i < largo; i += paquete) {
        const int fin = i + paquete < largo ? i + paquete : largo;
        for (int j = i + 2; j < fin; ++j)
            d[n++] = d[j];
    }
    return n;
}

} // namespace Chips

#endif // CONEXION_CHIPS_H
