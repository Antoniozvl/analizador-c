/* errores.c - Implementación de la lista de errores compartida. */

#include "comun/errores.h"

#include <stdarg.h>     // Para manejar argumentos variables en agregarError
#include <stdio.h>      // Para snprintf y vsnprintf
#include <string.h>     // Para strcmp para comparar cadenas

void agregarError(ListaErrores *lista, const char *fase, int linea, int columna, const char *formato, ...) {
    ErrorInfo *e;       // Puntero al nuevo ErrorInfo
    va_list args;       // Para recorrer los argumentos adicionales (...)

    // Si la lista está llena, solo se lleva la cuenta
    // Se utiliza -> para acceder a los campos de la estructura a través del puntero, equivale a (*lista).cantidad
    if (lista->cantidad >= MAX_ERRORES) {
        lista->descartados++;
        return;
    }

    // El nuevo error se agrega al final de la lista obteniendo el puntero al siguiente ErrorInfo disponible
    e = &lista->items[lista->cantidad++];
    // Copia la cadena fase a un arreglo de caracteres, asegurando que no se desborde
    snprintf(e->fase, FASE_MAX, "%s", fase);
    // Asigna los valores de línea y columna
    e->linea = linea;
    e->columna = columna;

    // Arma el mensaje igual que printf. vsnprintf nunca se pasa del tamaño
    // Ej. "se esperaba ; pero se encontró %s", "if" -> "se esperaba ; pero se encontró if"
    va_start(args, formato);                                // Inicializa args para recorrer los argumentos variables
    vsnprintf(e->mensaje, MENSAJE_MAX, formato, args);      // Escribe el mensaje formateado en e->mensaje, usando args
    va_end(args);                                           // Limpia args
}

int contarErrores(const ListaErrores *lista, const char *fase) {
    // Recorre la lista de errores y cuenta cuántos tienen la fase indicada (strcmp compara si 2 cadenas son iguales)
    int i, total = 0;
    for (i = 0; i < lista->cantidad; i++) {
        if (strcmp(lista->items[i].fase, fase) == 0) total++;
    }
    return total;
}

int escribirErrores(const ListaErrores *lista, const char *ruta) {
    int i;
    FILE *f = fopen(ruta, "w");     // Abre el archivo para escritura (lo crea o lo sobrescribe)
    if (f == NULL) return 0;

    // Sin errores
    if (lista->cantidad == 0) {
        fputs("Sin errores.\n", f); // Escribe la cadena "Sin errores." en el archivo, no interpreta especificadores como %s, %d
    }

    // Recorre la lista de errores y escribe cada uno en el archivo
    for (i = 0; i < lista->cantidad; i++) {
        const ErrorInfo *e = &lista->items[i];
        fprintf(f, "[%s] Línea %d", e->fase, e->linea);
        if (e->columna > 0) fprintf(f, ", col %d", e->columna);   // sin columna: se omite
        fprintf(f, ": %s\n", e->mensaje);
    }

    // Si hubo errores que no se pudieron guardar, se indica al final del archivo
    if (lista->descartados > 0) {
        fprintf(f, "(%d errores no guardados: lista llena)\n", lista->descartados);
    }

    fclose(f);
    return 1;
}
