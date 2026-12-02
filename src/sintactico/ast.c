/*
ast.c - Implementación de funciones para el Árbol de Sintaxis Abstracta (AST)

- El AST representa la estructura jerárquica del código fuente después del análisis sintáctico.
- Cada nodo del AST corresponde a una construcción del lenguaje (programa, declaración, expresión, etc.).
- Los nodos contienen información sobre su tipo, posición en el código fuente y datos específicos según el tipo de nodo.
- Se proporciona una lista dinámica de nodos para representar bloques de código y listas de declaraciones o sentencias.
- Se incluyen funciones para crear nodos, agregar nodos a listas, liberar la memoria del AST y exportar el AST a un archivo DOT para visualización con Graphviz.
*/

#include "ast.h"

#include <stdlib.h>
#include <stdio.h>
#include <string.h>

/* ------------------------------------------------------------------ */
/* Arbol de sintaxis abstracto (AST)                                  */
/* ------------------------------------------------------------------ */

// Reserva memoria para un nuevo nodo y lo inicializa con el tipo y la posición en el código fuente
Nodo *crearNodo(TipoNodo tipo, int linea, int columna) {
    Nodo *nodo = calloc(1, sizeof(Nodo));       // calloc inicializa los campos a cero

    if (nodo == NULL) {
        return NULL;
    }

    nodo->tipo = tipo;
    nodo->linea = linea;
    nodo->columna = columna;

    return nodo;
}

int agregarNodo(ListaNodos *lista, Nodo *nodo) {
    // Verifica si la lista o el nodo existen
    if (lista == NULL || nodo == NULL) {
        return 0;
    }

    // Verifica si es necesario redimensionar la lista
    if (lista->cantidad == lista->capacidad) {
        // Si la capacidad es 0, inicializa con un tamaño de 4, de lo contrario, duplica la capacidad
        size_t nuevaCapacidad = (lista->capacidad == 0) ? 4 : lista->capacidad * 2;

        // Redimensiona la lista de nodos
        Nodo **nuevosItems = realloc(lista->items, nuevaCapacidad * sizeof(Nodo *));
    
        // Verifica si la redimensión fue exitosa
        if (nuevosItems == NULL) {
            return 0;
        }

        // Actualiza la lista con la nueva capacidad y los nuevos elementos
        lista->items = nuevosItems;
        lista->capacidad = nuevaCapacidad;
    }

    // Agrega el nuevo nodo a la lista
    lista->items[lista->cantidad++] = nodo;

    return 1;
}

// Copia un texto en memoria dinámica y devuelve un puntero a la copia
char *copiarTexto(const char *texto) {
    // Comprueba que el texto exista
    if (texto == NULL) {
        return NULL;
    }

    // Obtiene la cantidad de caracteres y suma 1 por el carácter de terminación '\0'
    size_t longitud = strlen(texto) + 1;

    // Reserva memoria para la copia
    char *copia = malloc(longitud);
    if (copia == NULL) {
        return NULL;
    }

    // Copia el texto original en la memoria recién asignada
    memcpy(copia, texto, longitud);

    return copia;
}

// Función auxiliar para liberar la memoria de los descendientes de un nodo, utilizada en liberarAST
static void liberarLista(ListaNodos *lista) {
    if (lista == NULL) {
        return;
    }

    // Libera todos los nodos de la lista
    for (size_t i = 0; i < lista->cantidad; i++) {
        liberarAST(lista->items[i]);
    }

    // Libera la memoria de la lista de nodos
    free(lista->items);

    // Reinicia la lista
    lista->items = NULL;
    lista->cantidad = 0;
    lista->capacidad = 0;
}

// Libera un nodo y todos sus descendientes
void liberarAST(Nodo *raiz) {
    // Verifica si el nodo es NULL
    if (raiz == NULL) {
        return;
    }

    // Libera los recursos específicos según el tipo de nodo
    switch (raiz->tipo) {
        case NODO_PROGRAMA:
            liberarLista(&raiz->datos.programa.includes);
            liberarAST(raiz->datos.programa.bloque);
            break;

        case NODO_INCLUDE:
            free(raiz->datos.include.nombre);
            break;

        case NODO_BLOQUE:
            liberarLista(&raiz->datos.bloque.sentencias);
            break;

        case NODO_DECL:
            liberarLista(&raiz->datos.declaracion.variables);
            break;

        case NODO_VARIABLE:
            free(raiz->datos.variable.nombre);
            liberarAST(raiz->datos.variable.inicializador);
            break;

        case NODO_ASIG:
            free(raiz->datos.asignacion.nombre);
            free(raiz->datos.asignacion.operador);
            liberarAST(raiz->datos.asignacion.expresion);
            break;

        case NODO_INC_DEC:
            free(raiz->datos.incDec.nombre);
            free(raiz->datos.incDec.operador);
            break;

        case NODO_IF:
            liberarAST(raiz->datos.condicional.condicion);
            liberarAST(raiz->datos.condicional.bloqueIf);
            liberarAST(raiz->datos.condicional.bloqueElse);
            break;

        case NODO_WHILE:
            liberarAST(raiz->datos.cicloWhile.condicion);
            liberarAST(raiz->datos.cicloWhile.bloque);
            break;

        case NODO_FOR:
            liberarAST(raiz->datos.cicloFor.inicializacion);
            liberarAST(raiz->datos.cicloFor.condicion);
            liberarAST(raiz->datos.cicloFor.paso);
            liberarAST(raiz->datos.cicloFor.bloque);
            break;

        case NODO_SCANF:
            free(raiz->datos.scanfNodo.formato);
            liberarLista(&raiz->datos.scanfNodo.variables);
            break;

        case NODO_PRINTF:
            free(raiz->datos.printfNodo.formato);
            liberarLista(&raiz->datos.printfNodo.argumentos);
            break;

        case NODO_RETURN:
            liberarAST(raiz->datos.retorno.expresion);
            break;

        case NODO_BIN_OP:
            free(raiz->datos.binOp.operador);
            liberarAST(raiz->datos.binOp.izquierda);
            liberarAST(raiz->datos.binOp.derecha);
            break;

        case NODO_UN_OP:
            free(raiz->datos.unOp.operador);
            liberarAST(raiz->datos.unOp.operando);
            break;

        case NODO_ID:
            free(raiz->datos.identificador.nombre);
            break;

        case NODO_LIT:
            free(raiz->datos.literal.valor);
            break;
    }

    // Libera la memoria del nodo actual
    free(raiz);
}

/* ------------------------------------------------------------------ */
/* Arbol de sintaxis abstracto (AST) .DOT para Graphviz               */
/* ------------------------------------------------------------------ */

// Función auxiliar para escribir texto en un archivo DOT, escapando caracteres especiales
static void escribirTextoDot(FILE *archivo, const char *texto) {
    // Si el texto es NULL, no hace nada
    if (texto == NULL) {
        return;
    }

    // Recorre cada linea del texto y la escribe en el archivo, escapando los caracteres especiales
    while (*texto != '\0') {
        // Escapa los caracteres especiales para el formato DOT y escribe el texto en el archivo
        switch (*texto) {
            case '\\':
                fputs("\\\\", archivo);
                break;

            case '"':
                fputs("\\\"", archivo);
                break;

            case '\n':
                fputs("\\n", archivo);
                break;
            
            case '\r':
                fputs("\\r", archivo);
                break;

            case '\t':
                fputs("\\t", archivo);
                break;

            default:
                fputc(*texto, archivo);
                break;
        }

        // Avanza al siguiente caracter
        texto++;
    }
}

// Función auxiliar para escribir la etiqueta de un nodo en un archivo DOT
static void escribirEtiquetaNodoDot(FILE *archivo, const Nodo *nodo) {
    // Identifica el tipo de nodo y escribe la etiqueta correspondiente
    switch (nodo->tipo) {
        case NODO_PROGRAMA:
            fputs("Programa", archivo);
            break;
        
        case NODO_INCLUDE:
            escribirTextoDot(archivo, nodo->datos.include.nombre);
            break;

        case NODO_BLOQUE:
            fputs("Bloque", archivo);
            break;

        case NODO_DECL:
            fputs("Declaracion: ", archivo);

            switch (nodo->datos.declaracion.tipoDato) {
                case TIPO_INT:
                    fputs("int", archivo);
                    break;
                
                case TIPO_FLOAT:
                    fputs("float", archivo);
                    break;

                case TIPO_CHAR:
                    fputs("char", archivo);
                    break;

                case TIPO_BOOL:
                    fputs("bool", archivo);
                    break;

                case TIPO_STRING:
                    fputs("string", archivo);
                    break;
            }
            break;
        
        case NODO_VARIABLE:
            fputs("Variable: ", archivo);
            escribirTextoDot(archivo, nodo->datos.variable.nombre);
            break;

        case NODO_ASIG:
            fputs("Asignacion: ", archivo);
            escribirTextoDot(archivo, nodo->datos.asignacion.nombre);
            escribirTextoDot(archivo, nodo->datos.asignacion.operador);
            break;

        case NODO_INC_DEC:
            fputs("IncDec: ", archivo);
            escribirTextoDot(archivo, nodo->datos.incDec.operador);
            escribirTextoDot(archivo, nodo->datos.incDec.nombre);
            break;

        case NODO_IF:
            fputs("If", archivo);
            break;

        case NODO_WHILE:
            fputs("While", archivo);
            break;

        case NODO_FOR:
            fputs("For", archivo);
            break;

        case NODO_SCANF:
            fputs("scanf", archivo);
            escribirTextoDot(archivo, nodo->datos.scanfNodo.formato);
            break;

        case NODO_PRINTF:
            fputs("printf", archivo);
            escribirTextoDot(archivo, nodo->datos.printfNodo.formato);
            break;

        case NODO_RETURN:
            fputs("Return", archivo);
            break;

        case NODO_BIN_OP:
            fputs("BinOp: ", archivo);
            escribirTextoDot(archivo, nodo->datos.binOp.operador);
            break;

        case NODO_UN_OP:
            fputs("UnOp: ", archivo);
            escribirTextoDot(archivo, nodo->datos.unOp.operador);
            break;

        case NODO_ID:
            fputs("ID: ", archivo);
            escribirTextoDot(archivo, nodo->datos.identificador.nombre);
            break;

        case NODO_LIT:
            fputs("Literal: ", archivo);
            escribirTextoDot(archivo, nodo->datos.literal.valor);
            break;
    }
}

// Función auxiliar para escribir un nodo
static int escribirNodoDot(FILE *archivo, const Nodo *nodo, int *contador) {
    // Verifica si el nodo es NULL
    if (nodo == NULL) {
        return -1;
    }

    // Obtener un identificador único para el nodo actual
    int id = (*contador)++;

    // Escribe la definición del nodo en el archivo DOT
    fprintf(archivo, "    nodo%d [label=\"", id);
    escribirEtiquetaNodoDot(archivo, nodo);
    fputs("\"];\n", archivo);

    // Devuelve el identificador para conectarlo
    return id;
}

// Función auxiliar para escribir un enlace entre dos nodos (recibe los identificadores de los nodos)
static void escribirEnlaceDot(FILE *archivo, int padre, int hijo) {
    if (padre < 0 || hijo < 0) {
        return;
    }

    // Formato Graphviz para enlace: nodo1 -> nodo2;
    fprintf(archivo, "    nodo%d -> nodo%d;\n", padre, hijo);
}

// Declaración anticipada de la función porque se ocupa en escribirListaDot, pero escribirListaDot se ocupa en escribirArbolNodoDot
static int escribirArbolNodoDot(FILE *archivo, const Nodo *nodo, int *contador);

// Función auxiliar para escribir una lista de nodos en un archivo DOT, conectando cada nodo con su padre
static void escribirListaDot(FILE *archivo, const ListaNodos *lista, int padre, int *contador) {
    // Recorre cada nodo de la lista
    for (size_t i = 0; i < lista->cantidad; i++) {
        Nodo *hijo = lista->items[i];

        // Escribe el nodo hijo y obtiene su identificador para conectarlo con el padre
        int idHijo = escribirArbolNodoDot(archivo, hijo, contador);
        escribirEnlaceDot(archivo, padre, idHijo);
    }
}

// Función recursiva para escribir un nodo y sus descendientes en un archivo DOT
static int escribirArbolNodoDot(FILE *archivo, const Nodo *nodo, int *contador) {
    // Escribe el nodo actual y obtiene su identificador, si es NULL devuelve -1
    int id = escribirNodoDot(archivo, nodo, contador);

    if (id < 0) {
        return -1;
    }

    // Según el tipo de nodo, escribe sus hijos y los conecta con el nodo actual
    switch (nodo->tipo) {
        case NODO_PROGRAMA:
            escribirListaDot(archivo, &nodo->datos.programa.includes, id, contador);

            int idBloque = escribirArbolNodoDot(archivo, nodo->datos.programa.bloque, contador);
            escribirEnlaceDot(archivo, id, idBloque);
            break;

        case NODO_INCLUDE:
            // No tiene hijos, solo se muestra el nombre del archivo incluido
            break;
        
        case NODO_BLOQUE:
            escribirListaDot(archivo, &nodo->datos.bloque.sentencias, id, contador);
            break;

        case NODO_DECL:
            escribirListaDot(archivo, &nodo->datos.declaracion.variables, id, contador);
            break;

        case NODO_VARIABLE:
            int idInicializador = escribirArbolNodoDot(archivo, nodo->datos.variable.inicializador, contador);
            escribirEnlaceDot(archivo, id, idInicializador);
            break;

        case NODO_ASIG:
            int idExpresion = escribirArbolNodoDot(archivo, nodo->datos.asignacion.expresion, contador);
            escribirEnlaceDot(archivo, id, idExpresion);
            break;

        // No tiene hijos, solo se muestra el operador
        case NODO_INC_DEC:
            break;

        case NODO_IF:
            int idCondicion = escribirArbolNodoDot(archivo, nodo->datos.condicional.condicion, contador);
            escribirEnlaceDot(archivo, id, idCondicion);

            int idBloqueIf = escribirArbolNodoDot(archivo, nodo->datos.condicional.bloqueIf, contador);
            escribirEnlaceDot(archivo, id, idBloqueIf);

            int idBloqueElse = escribirArbolNodoDot(archivo, nodo->datos.condicional.bloqueElse, contador);
            escribirEnlaceDot(archivo, id, idBloqueElse);
            break;

        case NODO_WHILE:
            int idCondWhile = escribirArbolNodoDot(archivo, nodo->datos.cicloWhile.condicion, contador);
            escribirEnlaceDot(archivo, id, idCondWhile);

            int idBloqueWhile = escribirArbolNodoDot(archivo, nodo->datos.cicloWhile.bloque, contador);
            escribirEnlaceDot(archivo, id, idBloqueWhile);
            break;
        
        case NODO_FOR:
            int idInicializacion = escribirArbolNodoDot(archivo, nodo->datos.cicloFor.inicializacion, contador);
            escribirEnlaceDot(archivo, id, idInicializacion);

            int idCondFor = escribirArbolNodoDot(archivo, nodo->datos.cicloFor.condicion, contador);
            escribirEnlaceDot(archivo, id, idCondFor);

            int idPaso = escribirArbolNodoDot(archivo, nodo->datos.cicloFor.paso, contador);
            escribirEnlaceDot(archivo, id, idPaso);

            int idBloqueFor = escribirArbolNodoDot(archivo, nodo->datos.cicloFor.bloque, contador);
            escribirEnlaceDot(archivo, id, idBloqueFor);
            break;

        case NODO_SCANF:
            escribirListaDot(archivo, &nodo->datos.scanfNodo.variables, id, contador);
            break;

        case NODO_PRINTF:
            escribirListaDot(archivo, &nodo->datos.printfNodo.argumentos, id, contador);
            break;

        case NODO_RETURN:
            int idExpresionRet = escribirArbolNodoDot(archivo, nodo->datos.retorno.expresion, contador);
            escribirEnlaceDot(archivo, id, idExpresionRet);
            break;

        case NODO_BIN_OP:
            int idIzquierda = escribirArbolNodoDot(archivo, nodo->datos.binOp.izquierda, contador);
            escribirEnlaceDot(archivo, id, idIzquierda);

            int idDerecha = escribirArbolNodoDot(archivo, nodo->datos.binOp.derecha, contador);
            escribirEnlaceDot(archivo, id, idDerecha);
            break;

        case NODO_UN_OP:
            int idOperando = escribirArbolNodoDot(archivo, nodo->datos.unOp.operando, contador);
            escribirEnlaceDot(archivo, id, idOperando);
            break;

        // NODO_ID y NODO_LIT no tienen hijos, solo se muestra el nombre o valor
        case NODO_ID:
        case NODO_LIT:
            break;
    }

    return id;
}

// Función principal para exportar el AST a un archivo DOT
int exportarASTDot(const Nodo *raiz, const char *ruta) {
    // Comprueba si la raíz y la ruta son válidas
    if (raiz == NULL || ruta == NULL) {
        return 0;
    }

    // Abre el archivo para escritura
    FILE *archivo = fopen(ruta, "w");

    // Comprueba si el archivo se abrió correctamente
    if (archivo == NULL) {
        return 0;
    }

    // Contador para generar identificadores únicos para los nodos
    int contador = 0;

    // Escribe la cabecera del archivo DOT
    fputs("digraph AST {\n", archivo);              // Grafo dirigido llamado AST
    fputs("    node [shape=box];\n", archivo);      // Todos los nodos tendrán forma de caja

    // Recorre el árbol y escribe cada nodo y sus enlaces en el archivo DOT
    escribirArbolNodoDot(archivo, raiz, &contador);

    // Escribe el cierre del archivo DOT y cierra el archivo
    fputs("}\n", archivo);
    int resultado = fclose(archivo);

    return (resultado == 0);
}
