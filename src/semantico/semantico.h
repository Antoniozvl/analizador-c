/*
semantico.h - Analizador semántico (tercera fase).

Recorre el AST que construyó el parser y revisa el SIGNIFICADO del programa:
  - Toda variable se declara antes de usarse y no se declara dos veces en el mismo ámbito.
  - Los tipos son consistentes en declaraciones, asignaciones, operaciones, condiciones y return.
  - scanf y printf están bien especificados: el formato (%d, %f, %c) coincide en cantidad y en tipo
    con los argumentos.
  - División entre cero con una constante, ++/-- sobre tipos que no los admiten, etc.

Además escribe en un archivo (semantico.txt) la TABLA DE SÍMBOLOS y la INTERPRETACIÓN SIMBÓLICA de cada
scanf y printf (qué leería y qué imprimiría).

Los errores se agregan a la lista compartida con la fase "semántico".
*/

#ifndef SEMANTICO_H
#define SEMANTICO_H

#include "comun/errores.h"
#include "sintactico/ast.h"

/* ---------------------------------------------------------------------------------------------
   OPCIONES DE ESTRICTEZ DE TIPOS (cambiar 1 por 0 y volver a compilar)

   SEM_PERMITIR_INT_A_FLOAT: 1 = un int puede usarse donde se espera un float (float x = 5;
                                 promedio = suma / 2.0;). Es la única conversión implícita permitida.
                             0 = tipos totalmente estrictos: int y float no se mezclan nunca.

   SEM_INT_COMO_CONDICION:   1 = if/while/for y los operadores && || ! aceptan un int (distinto de 0 es
                                 verdadero, como en C).
                             0 = solo se aceptan expresiones bool.
   --------------------------------------------------------------------------------------------- */
#define SEM_PERMITIR_INT_A_FLOAT 1
#define SEM_INT_COMO_CONDICION   1

/* Analiza el AST. Los errores se agregan a "errores" (fase "semántico") y el reporte (tabla de símbolos e
   interpretación de scanf/printf) se escribe en "ruta". El AST no se modifica ni se libera. */
void ejecutarSemantico(const Nodo *ast, ListaErrores *errores, const char *ruta);

#endif
