/*
errores.h - Lista de errores compartida por las tres fases.

Todas las fases (léxico, sintáctico y semántico) agregan sus errores a la
misma lista con agregarError(). Al final, main escribe todo en errores.txt.

No hay malloc: la lista es un arreglo de tamaño fijo (MAX_ERRORES).
Si se llena, los errores extra se cuentan en "descartados" y no se guardan.
*/

// include guard para evitar múltiples inclusiones
#ifndef ERRORES_H
#define ERRORES_H

#define MAX_ERRORES 1000    // Máximo de errores a almacenar
#define MENSAJE_MAX 256     // Máximo de caracteres en el mensaje de error
#define FASE_MAX    16      // Máximo de caracteres en el nombre de la fase

// Para que gcc revise los formatos de printf en agregarError
#ifdef __GNUC__
#define FORMATO_PRINTF(a, b) __attribute__((format(printf, a, b)))
#else
#define FORMATO_PRINTF(a, b)
#endif

typedef struct {
    char fase[FASE_MAX];        /* "léxico", "sintáctico" o "semántico" */
    int  linea;
    int  columna;               /* 0 si la fase no tiene columna */
    char mensaje[MENSAJE_MAX];
} ErrorInfo;

typedef struct {
    ErrorInfo items[MAX_ERRORES];
    int cantidad;               /* errores guardados */
    int descartados;            /* errores que ya no cupieron */
} ListaErrores;

/* Agrega un error. El mensaje se escribe como en printf:
agregarError(lista, "sintáctico", 5, 12, "se esperaba ; pero se encontró %s", lexema);
IMPORTANTE: si pasas texto del usuario, usa "%s" y no lo pongas en el formato. */
void agregarError(ListaErrores *lista, const char *fase, int linea, int columna, const char *formato, ...) FORMATO_PRINTF(5, 6);

// Cuántos errores hay de una fase ("léxico", "sintáctico", "semántico").
int contarErrores(const ListaErrores *lista, const char *fase);

/* Escribe errores.txt:  [fase] Línea L, col C: mensaje
Si no hay errores escribe "Sin errores.". Devuelve 1 si pudo escribir, 0 si no. */
int escribirErrores(const ListaErrores *lista, const char *ruta);

#endif
