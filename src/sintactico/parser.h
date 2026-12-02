#ifndef PARSER_H
#define PARSER_H

#include "lexico/lexer.h"
#include "comun/errores.h"
#include "sintactico/ast.h"

// Función principal del analizador sintáctico (parser).
/* Recibe la lista de tokens generada por el léxico, la lista de errores para registrar errores sintácticos,
puntero al puntero del nodo raíz del AST (para construir el árbol sintáctico abstracto) y la ruta del archivo de salida para guardar el AST */
void ejecutarParser(const ListaTokens *tokens, ListaErrores *errores, Nodo **ast, const char *ruta);

#endif
