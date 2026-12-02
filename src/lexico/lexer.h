/*
lexer.h - Analizador léxico

- El lexer llena una ListaTokens. El ÚLTIMO token siempre es FIN
  (tipo "FIN", lexema "FIN"), así el parser nunca se sale del arreglo.
- Línea y columna empiezan en 1. Un tabulador cuenta como 1 columna.
- Tipos de token (cadenas que se comparan con strcmp):
      "RESERVADA"   int float char bool void if else while for return main scanf printf true false
      "ID"          nombre de variable
      "NUM_ENT"     12
      "NUM_REAL"    3.14
      "CHAR_LIT"    'a'            (el lexema incluye las comillas)
      "CADENA"      "hola\n"       (el lexema incluye las comillas)
      "INCLUDE"     #include <stdio.h>   (la directiva completa)
      "OPERADOR"    = += -= *= /= ++ -- + - * / % < > <= >= == != && || ! &
      "DELIMITADOR" , ; ( ) { }
      "FIN"         marca de fin de entrada
- Para RESERVADA, OPERADOR y DELIMITADOR el parser compara el lexema:
      if (strcmp(t->tipo, "RESERVADA") == 0 && strcmp(t->lexema, "if") == 0) ...
*/

// include guard para evitar multiples inclusiones
#ifndef LEXER_H
#define LEXER_H

#include <stddef.h>

#include "comun/errores.h"

#define TIPO_MAX    16              // Largo máximo del nombre del tipo
#define LEXEMA_MAX  512             // Largo máximo de un lexema (si se pasa, se trunca y se avisa)
#define MAX_TOKENS  20000           // Tokens máximos por programa (incluye el FIN)
#define MAX_CODIGO  (1024 * 1024)   // Tamaño máximo del archivo de entrada: 1 MB

// Token: lexema ya clasificado, con su posición en el código fuente
typedef struct {
    char tipo[TIPO_MAX];
    char lexema[LEXEMA_MAX];
    int  linea;
    int  columna;
} Token;

typedef struct {
    Token items[MAX_TOKENS];
    int   cantidad;           /* tokens guardados, contando el FIN */
} ListaTokens;

/* Lee el archivo completo en `buffer` (termina en '\0'). Quita el BOM UTF-8.
Devuelve: 0 = bien, 1 = no se pudo abrir, 2 = el archivo no cabe en `capacidad`. */
int leerArchivo(const char *ruta, char *buffer, size_t capacidad);

/* Convierte el código (cadena terminada en '\0') en tokens.
Los errores léxicos se agregan a `errores` con fase "léxico" y el análisis continúa después de cada uno. */
void analizarLexico(const char *codigo, ListaTokens *tokens, ListaErrores *errores);

/* Escribe tokens.txt:  TIPO|lexema|línea|columna y una última línea FIN.
Devuelve 1 si pudo escribir, 0 si no. */
int escribirTokens(const ListaTokens *tokens, const char *ruta);

#endif
