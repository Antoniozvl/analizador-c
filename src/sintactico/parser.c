#include "parser.h"

#include <stdio.h>
#include <string.h>
#include <stdlib.h>

// Estructura que representa el estado del parser.
typedef struct {
    const ListaTokens *tokens;
    ListaErrores *errores;
    int actual;
    FILE *archivoArbol;
    int nivelArbol;
    int totalErrores;   // Cuántos errores se han detectado (solo se guarda el primero)
} Parser;

// Declaraciones anticipadas para seguir la gramática
static Nodo *Programa(Parser *parser);
static ListaNodos ListaInc(Parser *parser);
static void ParamOpt(Parser *parser);
static Nodo *Bloque(Parser *parser);
static ListaNodos ListaSent(Parser *parser);
static Nodo *Sent(Parser *parser, int *correcta); // *correcta indica si la sentencia fue reconocida correctamente

static Nodo *Decl(Parser *parser);
static TipoDato Tipo(Parser *parser);
static Nodo *DeclItem(Parser *parser);
static ListaNodos ListaDeclR(Parser *parser);
static Nodo *InitOpt(Parser *parser);

static Nodo *Asignacion(Parser *parser);
static Nodo *AsigResto(Parser *parser, const char *nombre, int linea, int columna);
static char *OpAsig(Parser *parser);

static Nodo *IfSent(Parser *parser);
static Nodo *ElseOpt(Parser *parser);
static Nodo *ElseCuerpo(Parser *parser);
static Nodo *WhileSent(Parser *parser);
static Nodo *ForSent(Parser *parser);
static Nodo *ForInit(Parser *parser);
static Nodo *ForPaso(Parser *parser);
static Nodo *ExprOpt(Parser *parser);

static Nodo *ScanfSent(Parser *parser);
static ListaNodos ListaDir(Parser *parser);
static ListaNodos ListaDirR(Parser *parser);
static Nodo *PrintfSent(Parser *parser);
static ListaNodos PrintfArgs(Parser *parser);

static Nodo *Expr(Parser *parser);
static Nodo *OrE(Parser *parser);
static Nodo *OrR(Parser *parser, Nodo *izquierda);
static Nodo *AndE(Parser *parser);
static Nodo *AndR(Parser *parser, Nodo *izquierda);
static Nodo *EqE(Parser *parser);
static Nodo *EqR(Parser *parser, Nodo *izquierda);
static Nodo *RelE(Parser *parser);
static Nodo *RelR(Parser *parser, Nodo *izquierda);
static Nodo *AddE(Parser *parser);
static Nodo *AddR(Parser *parser, Nodo *izquierda);
static Nodo *MulE(Parser *parser);
static Nodo *MulR(Parser *parser, Nodo *izquierda);
static Nodo *UnE(Parser *parser);
static Nodo *Prim(Parser *parser);

/* ------------------------------------------------------------------ */
/* Manejo del parser                                                  */
/* ------------------------------------------------------------------ */

// Función auxiliar para obtener el token actual del parser
static const Token *tokenActual(const Parser *parser) {
    if (parser->actual >= parser->tokens->cantidad) {
        return NULL; // No hay más tokens
    }

    // Devuelve un puntero al token actual en la lista de tokens
    return &parser->tokens->items[parser->actual];
}

// Función auxiliar para verificar si el token actual es del tipo esperado
static int esTipo(const Parser *parser, const char *tipo) {
    const Token *token = tokenActual(parser);

    if (token == NULL) {
        return 0; // No hay token actual
    }

    // Compara el tipo del token actual con el tipo esperado
    return strcmp(token->tipo, tipo) == 0;
}

// Función auxiliar para verificar si el token actual tiene el lexema esperado
static int esLexema(const Parser *parser, const char *tipo, const char *lexema) {
    const Token *token = tokenActual(parser);

    if (token == NULL) {
        return 0; // No hay token actual
    }

    // Compara el tipo y el lexema del token actual con los valores esperados
    return strcmp(token->tipo, tipo) == 0 && (lexema == NULL || strcmp(token->lexema, lexema) == 0);
}

// Función auxiliar para avanzar al siguiente token
static void avanzarToken(Parser *parser) {
    // Verifica si hay más tokens antes de avanzar (-1 por el token FIN)
    if (parser->actual < parser->tokens->cantidad - 1) {
        parser->actual++;
    }
}

/* Función auxiliar para registrar un error de sintaxis.

   MANEJO DE ERRORES
   - Solo se guarda el PRIMER error: el parser no tiene recuperación, así que todo lo que venga después sería
     consecuencia suyo (por ejemplo, un ';' faltante provocaba además "se esperaba '}'") y confundiría.
   - A los mensajes "se esperaba ..." se les agrega qué se encontró en su lugar.
   - Si el token que estorba está en una línea posterior, lo que "falta" va justo después del token anterior,
     así que el error se reporta ahí (donde falta el ';' o el ')') y no en la línea siguiente. */
static void registrarError(Parser *parser, const char *mensaje) {
    const Token *token = tokenActual(parser);

    parser->totalErrores++;

    if (parser->totalErrores > 1) {
        return; // Ya hay un error registrado: los siguientes son consecuencia del primero
    }

    if (token == NULL) {
        return; // No hay token actual para dar la posición
    }

    int linea = token->linea;
    int columna = token->columna;
    char completo[512];   // más grande que MENSAJE_MAX: agregarError recorta si hace falta
    snprintf(completo, sizeof completo, "%s", mensaje);

    if (strncmp(mensaje, "se esperaba", 11) == 0) {
        int esFin = (strcmp(token->tipo, "FIN") == 0);
        char encontrado[80];

        if (esFin) {
            snprintf(encontrado, sizeof encontrado, "el final del archivo");
        } else {
            snprintf(encontrado, sizeof encontrado, "'%.60s'", token->lexema);
        }

        if (parser->actual > 0 && (esFin || token->linea > parser->tokens->items[parser->actual - 1].linea)) {
            const Token *anterior = &parser->tokens->items[parser->actual - 1];
            linea = anterior->linea;
            columna = anterior->columna + (int)strlen(anterior->lexema);

            if (esFin) {
                snprintf(completo, sizeof completo, "%.150s, después de '%.60s', pero se llegó al final del archivo", mensaje, anterior->lexema);
            } else {
                snprintf(completo, sizeof completo, "%.130s, después de '%.60s', pero la línea %d empieza con %s", mensaje, anterior->lexema, token->linea, encontrado);
            }
        } else {
            snprintf(completo, sizeof completo, "%.170s pero se encontró %s", mensaje, encontrado);
        }
    }

    agregarError(parser->errores, "sintáctico", linea, columna, "%s", completo);
}

/* ------------------------------------------------------------------ */
/* arbol.txt                                                          */
/* ------------------------------------------------------------------ */

// Función auxiliar para iniciar la producción de un nodo en el árbol de sintaxis
static void iniciarProduccion(Parser *parser, const char *nombre) {
    // Indenta según el nivel actual del árbol para reflejar la jerarquía
    for (int i = 0; i < parser->nivelArbol; i++) {
        fputs("  ", parser->archivoArbol);
    }

    // Escribe el nombre de la producción en el archivo del árbol y aumenta el nivel de indentación
    fprintf(parser->archivoArbol, "%s\n", nombre);
    parser->nivelArbol++;
}

// Función auxiliar para finalizar la producción de un nodo en el árbol de sintaxis
static void finalizarProduccion(Parser *parser) {
    // Disminuye el nivel de indentación al finalizar la producción
    if (parser->nivelArbol > 0) {
        parser->nivelArbol--;
    }
}

// Función auxiliar para escribir un terminal en el árbol de sintaxis
static void escribirTerminal(Parser *parser, const char *lexema) {
    // Indenta según el nivel actual del árbol para reflejar la jerarquía
    for (int i = 0; i < parser->nivelArbol; i++) {
        fputs("  ", parser->archivoArbol);
    }

    // Escribe el lexema del token terminal en el archivo del árbol
    fprintf(parser->archivoArbol, "%s\n", lexema);
}

// Función auxiliar para escribir una producción vacía en el árbol de sintaxis
static void escribirEpsilon(Parser *parser) {
    // Indenta según el nivel actual del árbol para reflejar la jerarquía
    for (int i = 0; i < parser->nivelArbol; i++) {
        fputs("  ", parser->archivoArbol);
    }

    // Escribe "ε" para representar una producción vacía en el archivo del árbol
    fputs("ε\n", parser->archivoArbol);
}

// Función auxiliar para esperar un token específico (También es parte de la categoría de funciones que manejan el parser)
static int esperar(Parser *parser, const char *tipo, const char *lexema) {
    if (esLexema(parser, tipo, lexema)) {
        const Token *token = tokenActual(parser);
        escribirTerminal(parser, token->lexema);
        avanzarToken(parser);
        return 1; // Token esperado encontrado, escrito en el árbol y consumido
    }

    return 0; // Token esperado no encontrado
}

// Función auxiliar para consumir un token del tipo esperado y avanzar al siguiente token (También es parte de la categoría de funciones que manejan el parser)
static const Token *consumirTipo(Parser *parser, const char *tipo) {
    if (!esTipo(parser, tipo)) {
        return NULL; // El token actual no es del tipo esperado
    }

    const Token *token = tokenActual(parser);
    escribirTerminal(parser, token->lexema); // Escribe el lexema en el árbol
    avanzarToken(parser); // Avanza al siguiente token

    return token; // Devuelve el token consumido
}

/* ------------------------------------------------------------------ */
/* Verificación de gramática y construcción del AST                   */
/* ------------------------------------------------------------------ */

static int esperarObligatorio(Parser *parser, const char *tipo, const char *lexema) {
    if (esperar(parser, tipo, lexema)) {
        return 1; // Token esperado encontrado y consumido
    }

    // Si el token esperado no se encuentra, registrar un error de sintaxis
    char mensaje[MENSAJE_MAX];
    snprintf(mensaje, sizeof mensaje, "se esperaba '%s'%s", lexema, strcmp(lexema, "{") == 0 ? " (el cuerpo debe ir entre llaves)" : "");
    registrarError(parser, mensaje);
    return 0; // Error de sintaxis registrado
}

// Programa -> ListaInc 'int' 'main' '(' ParamOpt ')' Bloque
static Nodo *Programa(Parser *parser) {
    iniciarProduccion(parser, "Programa");

    // Obtener el token actual para determinar la línea y columna del nodo
    const Token *token = tokenActual(parser);
    int linea = token ? token->linea : 1;
    int columna = token ? token->columna : 1;

    // Crea primer nodo del programa
    Nodo *nodo = crearNodo(NODO_PROGRAMA, linea, columna);

    if (nodo == NULL) {
        registrarError(parser, "no se pudo crear el nodo Programa");
        finalizarProduccion(parser);
        return NULL; // Error al crear el nodo Programa
    }

    // ListaInc -> Lista de directivas de inclusión
    nodo->datos.programa.includes = ListaInc(parser);

    // Verifica si está 'int'
    if (!esperarObligatorio(parser, "RESERVADA", "int")) {
        liberarAST(nodo);
        finalizarProduccion(parser);
        return NULL; // Error de sintaxis: se esperaba 'int'
    }

    // Verifica si está 'main'
    if (!esperarObligatorio(parser, "RESERVADA", "main")) {
        liberarAST(nodo);
        finalizarProduccion(parser);
        return NULL; // Error de sintaxis: se esperaba 'main'
    }

    // Verifica si está '('
    if (!esperarObligatorio(parser, "DELIMITADOR", "(")) {
        liberarAST(nodo);
        finalizarProduccion(parser);
        return NULL; // Error de sintaxis: se esperaba '('
    }

    // ParamOpt -> Parámetros opcionales
    ParamOpt(parser);

    // Verifica si está ')'
    if (!esperarObligatorio(parser, "DELIMITADOR", ")")) {
        liberarAST(nodo);
        finalizarProduccion(parser);
        return NULL; // Error de sintaxis: se esperaba ')'
    }

    // Bloque -> Bloque de sentencias
    nodo->datos.programa.bloque = Bloque(parser);

    // Verifica si el nodo Bloque se creó correctamente
    if (nodo->datos.programa.bloque == NULL) {
        liberarAST(nodo);
        finalizarProduccion(parser);
        return NULL; // Error al crear el nodo Bloque
    }

    finalizarProduccion(parser);
    return nodo; // Devuelve el nodo Programa construido
}

// ListaInc -> INCLUDE ListaInc | ε
static ListaNodos ListaInc(Parser *parser) {
    ListaNodos lista = {0};                 // Inicializa la lista de nodos vacía
    int nivelInicial = parser->nivelArbol;  // Guarda el nivel inicial del árbol para manejar la indentación

    iniciarProduccion(parser, "ListaInc");

    // Mientras haya tokens de tipo INCLUDE, procesarlos
    while (esTipo(parser, "INCLUDE")) {
        const Token *token = consumirTipo(parser, "INCLUDE");

        if (token == NULL) {
            break; // No se pudo consumir el token INCLUDE, salir del bucle
        }

        // Crear un nodo para la directiva INCLUDE
        Nodo *nodo = crearNodo(NODO_INCLUDE, token->linea, token->columna);

        if (nodo == NULL) {
            registrarError(parser, "no se pudo crear el nodo INCLUDE");
            break; // Error al crear el nodo INCLUDE, salir del bucle
        }

        // Asignar el nombre del archivo incluido al nodo
        nodo->datos.include.nombre = copiarTexto(token->lexema);

        if (nodo->datos.include.nombre == NULL) {
            registrarError(parser, "no se pudo copiar el nombre del INCLUDE");
            liberarAST(nodo);
            break; // Error al copiar el nombre del INCLUDE, salir del bucle
        }

        if (!agregarNodo(&lista, nodo)) {
            registrarError(parser, "no se pudo agregar el nodo INCLUDE");
            liberarAST(nodo);
            break; // Error al agregar el nodo INCLUDE a la lista, salir del bucle
        }

        iniciarProduccion(parser, "ListaInc"); // ListaInc -> INCLUDE ListaInc
    }

    escribirEpsilon(parser); // Escribe ε para indicar el final de la lista de includes

    parser->nivelArbol = nivelInicial; // Restaurar el nivel de indentación al nivel inicial

    return lista;
}

// ParamOpt -> 'void' | ε
static void ParamOpt(Parser *parser) {
    iniciarProduccion(parser, "ParamOpt");

    // Verifica si el token actual es 'void'
    if (esLexema(parser, "RESERVADA", "void")) {
        esperar(parser, "RESERVADA", "void"); // Consume 'void' si está presente
    } else {
        escribirEpsilon(parser); // Escribe ε para indicar que no hay parámetros
    }

    finalizarProduccion(parser);
}

// Bloque -> '{' ListaSent '}'
static Nodo *Bloque(Parser *parser) {
    iniciarProduccion(parser, "Bloque");

    // Obtener el token actual para determinar la línea y columna del nodo
    const Token *token = tokenActual(parser);
    int linea = token ? token->linea : 1;
    int columna = token ? token->columna : 1;

    // Crea un nodo para el bloque
    Nodo *nodo = crearNodo(NODO_BLOQUE, linea, columna);

    if (nodo == NULL) {
        registrarError(parser, "no se pudo crear el nodo Bloque");
        finalizarProduccion(parser);
        return NULL; // Error al crear el nodo Bloque
    }

    // Verifica si está '{'
    if (!esperarObligatorio(parser, "DELIMITADOR", "{")) {
        liberarAST(nodo);
        finalizarProduccion(parser);
        return NULL; // Error de sintaxis: se esperaba '{'
    }

    // ListaSent -> Lista de sentencias dentro del bloque
    nodo->datos.bloque.sentencias = ListaSent(parser);

    // Verifica si está '}'
    if (!esperarObligatorio(parser, "DELIMITADOR", "}")) {
        liberarAST(nodo);
        finalizarProduccion(parser);
        return NULL; // Error de sintaxis: se esperaba '}'
    }

    finalizarProduccion(parser);

    return nodo; // Devuelve el nodo Bloque construido
}

// ListaSent -> Sent ListaSent | ε
static ListaNodos ListaSent(Parser *parser) {
    iniciarProduccion(parser, "ListaSent");
    ListaNodos lista = {0};                 // Inicializa la lista de nodos vacía
    int nivelInicial = parser->nivelArbol;  // Guarda el nivel inicial del árbol para manejar la indentación

    // Mientras haya tokens que puedan iniciar una sentencia, procesarlos
    while (!esLexema(parser, "DELIMITADOR", "}")) {
        // Si el token actual es FIN o no hay más tokens, salir del bucle
        if (esTipo(parser, "FIN") || tokenActual(parser) == NULL) {
            break;
        }

        int correcta = 0; // Variable para indicar si la sentencia fue reconocida correctamente

        // Crear un nodo para la sentencia actual
        Nodo *sentencia = Sent(parser, &correcta);

        // Verifica si se creó correctamente el nodo de la sentencia
        if (!correcta) {
            break; // Error al crear el nodo de la sentencia, salir del bucle
        }

        if (sentencia != NULL && !agregarNodo(&lista, sentencia)) {
            registrarError(parser, "no se pudo agregar la sentencia al bloque");
            liberarAST(sentencia);
            break; // Error al agregar la sentencia a la lista, salir del bucle
        }

        iniciarProduccion(parser, "ListaSent"); // ListaSent -> Sent ListaSent
    }

    escribirEpsilon(parser);            // Escribe ε para indicar el final de la lista de sentencias
    parser->nivelArbol = nivelInicial;  // Restaurar el nivel de indentación al nivel inicial

    return lista; // Devuelve la lista de sentencias construida
}

// Sent -> Decl ";" | Asignacion ";" | IfSent | WhileSent | ForSent | Bloque | ScanfSent ";" | PrintfSent ";" | 'return' Expr ";" | ';'
static Nodo *Sent(Parser *parser, int *correcta) {
    iniciarProduccion(parser, "Sent");

    // Crear un nodo para la sentencia actual y marcarla como no reconocida inicialmente
    Nodo *nodo = NULL;
    *correcta = 0;

    // Verifica si el token actual es una declaración (tipo de dato)
    if (esLexema(parser, "RESERVADA", "int") || esLexema(parser, "RESERVADA", "float") || 
    esLexema(parser, "RESERVADA", "char") || esLexema(parser, "RESERVADA", "bool")) {
        nodo = Decl(parser);

        if (nodo != NULL) {
            if (esperarObligatorio(parser, "DELIMITADOR", ";")) { // Verifica si está ';'
                *correcta = 1; // La sentencia fue reconocida correctamente
            } else {
                liberarAST(nodo);
                nodo = NULL; // Error de sintaxis: se esperaba ';'
            }
        }
    } else if (esTipo(parser, "ID") || esLexema(parser, "OPERADOR", "++") || esLexema(parser, "OPERADOR", "--")) {
        nodo = Asignacion(parser);

        if (nodo != NULL) {
            if (esperarObligatorio(parser, "DELIMITADOR", ";")) { // Verifica si está ';'
                *correcta = 1; // La sentencia fue reconocida correctamente
            } else {
                liberarAST(nodo);
                nodo = NULL; // Error de sintaxis: se esperaba ';'
            }
        }
    } else if (esLexema(parser, "RESERVADA", "if")) {
        nodo = IfSent(parser);
        *correcta = (nodo != NULL); // La sentencia fue reconocida correctamente si el nodo no es NULL
    } else if (esLexema(parser, "RESERVADA", "while")) {
        nodo = WhileSent(parser);
        *correcta = (nodo != NULL);
    } else if (esLexema(parser, "RESERVADA", "for")) {
        nodo = ForSent(parser);
        *correcta = (nodo != NULL);
    } else if (esLexema(parser, "DELIMITADOR", "{")) {
        nodo = Bloque(parser);
        *correcta = (nodo != NULL);
    } else if (esLexema(parser, "RESERVADA", "scanf")) {
        nodo = ScanfSent(parser);

        if (nodo != NULL) {
            if (esperarObligatorio(parser, "DELIMITADOR", ";")) { // Verifica si está ';'
                *correcta = 1; // La sentencia fue reconocida correctamente
            } else {
                liberarAST(nodo);
                nodo = NULL; // Error de sintaxis: se esperaba ';'
            }
        }
    } else if (esLexema(parser, "RESERVADA", "printf")) {
        nodo = PrintfSent(parser);

        if (nodo != NULL) {
            if (esperarObligatorio(parser, "DELIMITADOR", ";")) { // Verifica si está ';'
                *correcta = 1; // La sentencia fue reconocida correctamente
            } else {
                liberarAST(nodo);
                nodo = NULL; // Error de sintaxis: se esperaba ';'
            }
        }
    
    // 'return' Expr ';'
    } else if (esLexema(parser, "RESERVADA", "return")) {
        // Crear un nodo para la sentencia de retorno
        const Token *token = tokenActual(parser);
        nodo = crearNodo(NODO_RETURN, token->linea, token->columna);

        if (nodo == NULL) {
            registrarError(parser, "no se pudo crear el nodo RETURN");
        } else {
            esperar(parser, "RESERVADA", "return"); // Consume 'return'

            nodo->datos.retorno.expresion = Expr(parser); // Analiza la expresión de retorno

            // Verifica si la expresión de retorno se creó correctamente y si está ';'
            if (nodo->datos.retorno.expresion != NULL && esperarObligatorio(parser, "DELIMITADOR", ";")) {
                *correcta = 1; // La sentencia fue reconocida correctamente
            } else {
                liberarAST(nodo);
                nodo = NULL; // Error de sintaxis: se esperaba ';' o la expresión de retorno no se pudo analizar
            }
        }
    } else if (esLexema(parser, "DELIMITADOR", ";")) {
        // Sentencia vacía, solo consume el ';' (No genera un nodo AST)
        esperar(parser, "DELIMITADOR", ";");
        *correcta = 1; // La sentencia fue reconocida correctamente
    } else {
        // Si no se reconoce la sentencia, registrar un error de sintaxis
        registrarError(parser, "sentencia no reconocida");
    }

    finalizarProduccion(parser);

    return nodo; // Devuelve el nodo de la sentencia construida (o NULL si hubo un error)
}

// Decl -> Tipo DeclItem ListaDeclR
static Nodo *Decl(Parser *parser) {
    iniciarProduccion(parser, "Decl");

    // Obtener el token actual para determinar la línea y columna del nodo
    const Token *token = tokenActual(parser);
    int linea = token ? token->linea : 1;
    int columna = token ? token->columna : 1;

    // Crea un nodo para la declaración
    Nodo *nodo = crearNodo(NODO_DECL, linea, columna);

    if (nodo == NULL) {
        registrarError(parser, "no se pudo crear el nodo Decl");
        finalizarProduccion(parser);
        return NULL; // Error al crear el nodo Decl
    }

    // Tipo -> Tipo de dato de la declaración
    nodo->datos.declaracion.tipoDato = Tipo(parser);

    // DeclItem -> Elemento individual de la declaración
    Nodo *variable = DeclItem(parser);

    if (variable == NULL || !agregarNodo(&nodo->datos.declaracion.variables, variable)) {
        if (variable != NULL) {
            liberarAST(variable);
        }

        registrarError(parser, "no se pudo agregar la variable a la declaración");
        liberarAST(nodo);
        finalizarProduccion(parser);
        return NULL; // Error al agregar la variable a la declaración
    }         

    // ListaDeclR -> Lista de declaraciones adicionales
    ListaNodos adicionales = ListaDeclR(parser);

    // Agregar las declaraciones adicionales a la lista de variables del nodo Decl
    for (size_t i = 0; i < adicionales.cantidad; i++) {
        if (!agregarNodo(&nodo->datos.declaracion.variables, adicionales.items[i])) {
            registrarError(parser, "no se pudo agregar una variable a la declaración");

            // Liberar las variables adicionales que no se pudieron agregar
            for (size_t j = i; j < adicionales.cantidad; j++) {
                liberarAST(adicionales.items[j]);
            }

            free(adicionales.items);
            liberarAST(nodo);
            finalizarProduccion(parser);
            return NULL; // Error al agregar una variable a la declaración
        }
    }

    free(adicionales.items); // Liberar la memoria de la lista de declaraciones adicionales

    finalizarProduccion(parser);
    return nodo; // Devuelve el nodo Decl construido
}

// Tipo -> 'int' | 'float' | 'char' | 'bool'
static TipoDato Tipo(Parser *parser) {
    iniciarProduccion(parser, "Tipo");

    TipoDato tipo;

    // Verifica el tipo de dato según el token actual
    if (esLexema(parser, "RESERVADA", "int")) {
        tipo = TIPO_INT;
    } else if (esLexema(parser, "RESERVADA", "float")) {
        tipo = TIPO_FLOAT;
    } else if (esLexema(parser, "RESERVADA", "char")) {
        tipo = TIPO_CHAR;
    } else if (esLexema(parser, "RESERVADA", "bool")) {
        tipo = TIPO_BOOL;
    } else {
        registrarError(parser, "se esperaba un tipo de dato");
        finalizarProduccion(parser);
        return TIPO_INT; // Valor por defecto en caso de error
    }

    esperar(parser, "RESERVADA", tokenActual(parser)->lexema); // Consume el token del tipo de dato

    finalizarProduccion(parser);
    return tipo;
}

// DeclItem -> ID InitOpt
static Nodo *DeclItem(Parser *parser) {
    iniciarProduccion(parser, "DeclItem");

    // Consume y verifica que el token actual sea un identificador (ID)
    const Token *token = consumirTipo(parser, "ID");

    if (token == NULL) {
        registrarError(parser, "se esperaba un identificador en la declaración");
        finalizarProduccion(parser);
        return NULL; // Error de sintaxis: se esperaba un identificador
    }

    // Crear un nodo para la variable individual
    Nodo *nodo = crearNodo(NODO_VARIABLE, token->linea, token->columna);

    if (nodo == NULL) {
        registrarError(parser, "no se pudo crear el nodo Variable");
        finalizarProduccion(parser);
        return NULL; // Error al crear el nodo Variable
    }

    // Asignar el nombre de la variable al nodo
    nodo->datos.variable.nombre = copiarTexto(token->lexema);

    if (nodo->datos.variable.nombre == NULL) {
        registrarError(parser, "no se pudo copiar el nombre de la variable");
        liberarAST(nodo);
        finalizarProduccion(parser);
        return NULL; // Error al copiar el nombre de la variable
    }

    // InitOpt -> Inicializador opcional de la variable
    nodo->datos.variable.inicializador = InitOpt(parser);

    finalizarProduccion(parser);
    return nodo; // Devuelve el nodo Variable construido
}

// InitOpt -> '=' Expr | ε
static Nodo *InitOpt(Parser *parser) {
    iniciarProduccion(parser, "InitOpt");

    // Crear un nodo para el inicializador opcional
    Nodo *nodo = NULL;

    // '=' Expr -> Si el token actual es '=', analiza la expresión de inicialización
    if (esperar(parser, "OPERADOR", "=")) {
        nodo = Expr(parser); // Analiza la expresión de inicialización

        if (nodo == NULL) {
            registrarError(parser, "se esperaba una expresión como inicializador");
        }
    } else {
        escribirEpsilon(parser); // Escribe ε para indicar que no hay inicializador
    }

    finalizarProduccion(parser);
    return nodo; // Devuelve el nodo del inicializador opcional
}

// ListaDeclR -> ',' DeclItem ListaDeclR | ε
static ListaNodos ListaDeclR(Parser *parser) {
    iniciarProduccion(parser, "ListaDeclR");
    
    // Inicializa la lista de nodos vacía y guarda el nivel inicial del árbol para manejar la indentación
    ListaNodos lista = {0};
    int nivelInicial = parser->nivelArbol;

    // Mientras haya tokens que puedan iniciar una declaración adicional, procesarlos
    while (esLexema(parser, "DELIMITADOR", ",")) {
        esperar(parser, "DELIMITADOR", ","); // Consume ','

        // DeclItem -> Elemento individual de la declaración
        Nodo *variable = DeclItem(parser);

        if (variable == NULL) {
            registrarError(parser, "se esperaba una variable después de ','");
            break; // Error de sintaxis: se esperaba una variable después de ','
        }

        // Agregar la variable a la lista de declaraciones adicionales
        if (!agregarNodo(&lista, variable)) {
            registrarError(parser, "no se pudo agregar la variable a la declaración");
            liberarAST(variable);
            break; // Error al agregar la variable a la lista, salir del bucle
        }

        iniciarProduccion(parser, "ListaDeclR"); // ListaDeclR -> ',' DeclItem ListaDeclR
    }

    escribirEpsilon(parser);            // Escribe ε para indicar el final de la lista de declaraciones adicionales
    parser->nivelArbol = nivelInicial;  // Restaurar el nivel de indentación al nivel inicial

    finalizarProduccion(parser);
    return lista; // Devuelve la lista de declaraciones adicionales construida
}

// Asignacion -> ID AsigResto | '++' ID | '--' ID
static Nodo *Asignacion(Parser *parser) {
    iniciarProduccion(parser, "Asignacion");

    // Obtener el token actual y creamos el nodo
    const Token *token = tokenActual(parser);
    Nodo *nodo = NULL;

    if (token == NULL) {
        registrarError(parser, "se esperaba una asignación");
        finalizarProduccion(parser);
        return NULL; // Error de sintaxis: se esperaba una asignación
    }

    // '++' ID -> Incremento de variable
    if (esLexema(parser, "OPERADOR", "++")) {
        esperar(parser, "OPERADOR", "++"); // Consume '++'

        // Verifica si el siguiente token es un identificador (ID)
        const Token *identificador = consumirTipo(parser, "ID");

        if (identificador == NULL) {
            registrarError(parser, "se esperaba un identificador después de '++'");
        } else {
            // Crear un nodo para el incremento de variable
            nodo = crearNodo(NODO_INC_DEC, identificador->linea, identificador->columna);

            if (nodo == NULL) {
                registrarError(parser, "no se pudo crear el nodo de incremento");
            } else {
                // Nodo de incremento prefijo
                nodo->datos.incDec.nombre = copiarTexto(identificador->lexema);
                nodo->datos.incDec.operador = copiarTexto("++");

                if (nodo->datos.incDec.nombre == NULL || nodo->datos.incDec.operador == NULL) {
                    registrarError(parser, "no se pudo guardar el incremento");
                    liberarAST(nodo);
                    nodo = NULL; // Error al copiar el nombre o el operador del incremento
                }
            }
        }
    }

    // '--' ID -> Decremento de variable
    else if (esLexema(parser, "OPERADOR", "--")) {
        esperar(parser, "OPERADOR", "--"); // Consume '--'

        // Verifica si el siguiente token es un identificador (ID)
        const Token *identificador = consumirTipo(parser, "ID");

        if (identificador == NULL) {
            registrarError(parser, "se esperaba un identificador después de '--'");
        } else {
            // Crear un nodo para el decremento de variable
            nodo = crearNodo(NODO_INC_DEC, identificador->linea, identificador->columna);

            if (nodo == NULL) {
                registrarError(parser, "no se pudo crear el nodo de decremento");
            } else {
                // Nodo de decremento prefijo
                nodo->datos.incDec.nombre = copiarTexto(identificador->lexema);
                nodo->datos.incDec.operador = copiarTexto("--");

                if (nodo->datos.incDec.nombre == NULL || nodo->datos.incDec.operador == NULL) {
                    registrarError(parser, "no se pudo guardar el decremento");
                    liberarAST(nodo);
                    nodo = NULL; // Error al copiar el nombre o el operador del decremento
                }
            }
        }
    }

    // ID AsigResto -> Asignación de variable
    else if (esLexema(parser, "ID", NULL)) {
        const Token *identificador = consumirTipo(parser, "ID");

        // AsigResto -> Resto de la asignación (operador y expresión)
        nodo = AsigResto(parser, identificador->lexema, identificador->linea, identificador->columna);
    }

    // Si no se reconoce ninguna forma de asignación, registrar un error de sintaxis
    else {
        registrarError(parser, "se esperaba un identificador o un operador de incremento/decremento");
    }

    finalizarProduccion(parser);
    return nodo;
}

// AsigResto -> OpAsig Expr | '++' | '--'
static Nodo *AsigResto(Parser *parser, const char *nombre, int linea, int columna) {
    iniciarProduccion(parser, "AsigResto");

    // Crear un nodo para la asignación
    Nodo *nodo = NULL;

    // '++' -> Incremento de variable
    if (esLexema(parser, "OPERADOR", "++")) {
        esperar(parser, "OPERADOR", "++"); // Consume '++'

        // Crear un nodo para el incremento de variable
        nodo = crearNodo(NODO_INC_DEC, linea, columna);

        if (nodo == NULL) {
            registrarError(parser, "no se pudo crear el nodo de incremento");
        } else {
            // Nodo de incremento postfijo
            nodo->datos.incDec.nombre = copiarTexto(nombre);
            nodo->datos.incDec.operador = copiarTexto("++");

            if (nodo->datos.incDec.nombre == NULL || nodo->datos.incDec.operador == NULL) {
                registrarError(parser, "no se pudo guardar el incremento");
                liberarAST(nodo);
                nodo = NULL; // Error al copiar el nombre o el operador del incremento
            }
        }
    }

    // '--' -> Decremento de variable
    else if (esLexema(parser, "OPERADOR", "--")) {
        esperar(parser, "OPERADOR", "--"); // Consume '--'

        // Crear un nodo para el decremento de variable
        nodo = crearNodo(NODO_INC_DEC, linea, columna);

        if (nodo == NULL) {
            registrarError(parser, "no se pudo crear el nodo de decremento");
        } else {
            // Nodo de decremento postfijo
            nodo->datos.incDec.nombre = copiarTexto(nombre);
            nodo->datos.incDec.operador = copiarTexto("--");

            if (nodo->datos.incDec.nombre == NULL || nodo->datos.incDec.operador == NULL) {
                registrarError(parser, "no se pudo guardar el decremento");
                liberarAST(nodo);
                nodo = NULL; // Error al copiar el nombre o el operador del decremento
            }
        }
    }

    // OpAsig Expr -> Asignación con operador y expresión
    else {
        // Obtener el operador de asignación
        char *operador = OpAsig(parser);

        if (operador != NULL) {
            // Crear un nodo para la asignación
            nodo = crearNodo(NODO_ASIG, linea, columna);

            if (nodo == NULL) {
                registrarError(parser, "no se pudo crear el nodo de asignación");
                free(operador);
            } else {
                // Asignar el nombre de la variable, el operador de asignación y la expresión al nodo
                // (el nodo se queda con la copia que devolvió OpAsig: antes se copiaba otra vez y la primera se perdía)
                nodo->datos.asignacion.nombre = copiarTexto(nombre);
                nodo->datos.asignacion.operador = operador;
                nodo->datos.asignacion.expresion = Expr(parser);

                if (nodo->datos.asignacion.nombre == NULL || nodo->datos.asignacion.operador == NULL || nodo->datos.asignacion.expresion == NULL) {
                    registrarError(parser, "no se pudo guardar la asignación");
                    liberarAST(nodo);
                    nodo = NULL; // Error al copiar el nombre, el operador o la expresión de la asignación
                }
            }
        }
        
        // Si no se reconoce un operador de asignación, incremento o decremento, registrar un error de sintaxis
        else {
            registrarError(parser, "se esperaba un operador de asignación, incremento o decremento");
        }
    }

    finalizarProduccion(parser);
    return nodo; // Devuelve el nodo de la asignación construida
}

// OpAsig -> '=' | '+=' | '-=' | '*=' | '/='
static char *OpAsig(Parser *parser) {
    iniciarProduccion(parser, "OpAsig");

    // Obtener el token actual
    const Token *token = tokenActual(parser);
    char *operador = NULL;

    // Verifica si el token actual es un operador de asignación válido
    if (token != NULL && strcmp(token->tipo, "OPERADOR") == 0) {
        if (strcmp(token->lexema, "=") == 0 || strcmp(token->lexema, "+=") == 0 ||
            strcmp(token->lexema, "-=") == 0 || strcmp(token->lexema, "*=") == 0 ||
            strcmp(token->lexema, "/=") == 0) {
            operador = copiarTexto(token->lexema); // Copia el lexema del operador

            escribirTerminal(parser, token->lexema); // Escribe el operador en el árbol
            avanzarToken(parser); // Avanza al siguiente token
        }
    }

    if (operador == NULL) {
        registrarError(parser, "se esperaba un operador de asignación");
        escribirEpsilon(parser); // Escribe ε para indicar que no se encontró un operador de asignación
    }

    finalizarProduccion(parser);
    return operador; // Devuelve el operador de asignación encontrado
}

// IfSent -> 'if' '(' Expr ')' Bloque ElseOpt
static Nodo *IfSent(Parser *parser) {
    iniciarProduccion(parser, "IfSent");

    // Obtener el token actual
    const Token *token = tokenActual(parser);
    
    if (token == NULL) {
        registrarError(parser, "se esperaba una sentencia if");
        finalizarProduccion(parser);
        return NULL; // Error de sintaxis: se esperaba una sentencia if
    }

    // Obtener la línea y columna del token actual para crear el nodo IfSent
    int linea = token->linea;
    int columna = token->columna;

    // Inicializar el nodo y sus campos en NULL
    Nodo *condicion = NULL;
    Nodo *bloqueIf = NULL;
    Nodo *bloqueElse = NULL;
    Nodo *nodo = NULL;

    // Consume 'if'
    esperar(parser, "RESERVADA", "if");

    // Verifica si está '('
    if (!esperarObligatorio(parser, "DELIMITADOR", "(")) {
        finalizarProduccion(parser);
        return NULL; // Error de sintaxis: se esperaba '('
    }

    // Expr -> Expresión de la condición del if
    condicion = Expr(parser);

    if (condicion == NULL) {
        registrarError(parser, "se esperaba una condición después de 'if'");
        finalizarProduccion(parser);
        return NULL; // Error de sintaxis: se esperaba una condición
    }

    // Verifica si está ')'
    if (!esperarObligatorio(parser, "DELIMITADOR", ")")) {
        liberarAST(condicion);
        finalizarProduccion(parser);
        return NULL; // Error de sintaxis: se esperaba ')'
    }

    // Bloque -> Bloque de sentencias del if
    bloqueIf = Bloque(parser);

    if (bloqueIf == NULL) {
        registrarError(parser, "se esperaba un bloque después de la condición del if");
        liberarAST(condicion);
        finalizarProduccion(parser);
        return NULL; // Error de sintaxis: se esperaba un bloque
    }

    // ElseOpt -> Bloque opcional del else
    bloqueElse = ElseOpt(parser);

    // Crear nodo de condición if
    nodo = crearNodo(NODO_IF, linea, columna);

    if (nodo == NULL) {
        registrarError(parser, "no se pudo crear el nodo If");

        liberarAST(condicion);
        liberarAST(bloqueIf);
        liberarAST(bloqueElse);
        
        finalizarProduccion(parser);
        return NULL; // Error al crear el nodo If
    }

    // Asignar los nodos de condición, bloque if y bloque else al nodo IfSent
    nodo->datos.condicional.condicion = condicion;
    nodo->datos.condicional.bloqueIf = bloqueIf;
    nodo->datos.condicional.bloqueElse = bloqueElse;

    finalizarProduccion(parser);
    return nodo; // Devuelve el nodo IfSent construido
}

// ElseOpt -> 'else' ElseCuerpo | ε
static Nodo *ElseOpt(Parser *parser) {
    iniciarProduccion(parser, "ElseOpt");

    // Crear un nodo para el else opcional
    Nodo *nodo = NULL;

    // Verifica si el token actual es 'else'
    if (esLexema(parser, "RESERVADA", "else")) {
        esperar(parser, "RESERVADA", "else"); // Consume 'else'

        // ElseCuerpo -> Bloque | IfSent
        nodo = ElseCuerpo(parser);

        if (nodo == NULL) {
            registrarError(parser, "se esperaba un bloque o una sentencia if después de 'else'");
        }
    } else {
        escribirEpsilon(parser); // Escribe ε para indicar que no hay else
    }

    finalizarProduccion(parser);
    return nodo;
}

// ElseCuerpo -> Bloque | IfSent
static Nodo *ElseCuerpo(Parser *parser) {
    iniciarProduccion(parser, "ElseCuerpo");

    // Crear un nodo para el cuerpo del else
    Nodo *nodo = NULL;

    // Verifica si el token actual es '{' para un bloque
    if (esLexema(parser, "DELIMITADOR", "{")) {
        nodo = Bloque(parser); // Analiza el bloque del else
    }

    // Verifica si el token actual es 'if' para una sentencia if
    else if (esLexema(parser, "RESERVADA", "if")) {
        nodo = IfSent(parser); // Analiza la sentencia if del else
    } else {
        registrarError(parser, "se esperaba un bloque o una sentencia if");
    }

    finalizarProduccion(parser);
    return nodo; // Devuelve el nodo del cuerpo del else construido
}

// WhileSent -> 'while' '(' Expr ')' Bloque
static Nodo *WhileSent(Parser *parser) {
    iniciarProduccion(parser, "WhileSent");

    // Obtener el token actual
    const Token *token = tokenActual(parser);
    
    if (token == NULL) {
        registrarError(parser, "se esperaba una sentencia while");
        finalizarProduccion(parser);
        return NULL; // Error de sintaxis: se esperaba una sentencia while
    }

    // Obtener la línea y columna del token actual para crear el nodo WhileSent
    int linea = token->linea;
    int columna = token->columna;

    // Inicializa el nodo y sus campos en NULL
    Nodo *condicion = NULL;
    Nodo *bloque = NULL;
    Nodo *nodo = NULL;

    // Consume 'while'
    esperar(parser, "RESERVADA", "while");

    // Verifica si está '('
    if (!esperarObligatorio(parser, "DELIMITADOR", "(")) {
        finalizarProduccion(parser);
        return NULL; // Error de sintaxis: se esperaba '('
    }

    // Expr -> Expresión de la condición del while
    condicion = Expr(parser);

    if (condicion == NULL) {
        registrarError(parser, "se esperaba una condición después de 'while'");
        finalizarProduccion(parser);
        return NULL; // Error de sintaxis: se esperaba una condición
    }

    // Verifica si está ')'
    if (!esperarObligatorio(parser, "DELIMITADOR", ")")) {
        liberarAST(condicion);
        finalizarProduccion(parser);
        return NULL; // Error de sintaxis: se esperaba ')'
    }

    // Bloque -> Bloque de sentencias del while
    bloque = Bloque(parser);

    if (bloque == NULL) {
        registrarError(parser, "se esperaba un bloque después de la condición del while");
        liberarAST(condicion);
        finalizarProduccion(parser);
        return NULL; // Error de sintaxis: se esperaba un bloque
    }

    // Crear nodo de condición while
    nodo = crearNodo(NODO_WHILE, linea, columna);

    if (nodo == NULL) {
        registrarError(parser, "no se pudo crear el nodo While");

        liberarAST(condicion);
        liberarAST(bloque);
        
        finalizarProduccion(parser);
        return NULL; // Error al crear el nodo While
    }

    // Asignar los nodos de condición y bloque al nodo WhileSent
    nodo->datos.cicloWhile.condicion = condicion;
    nodo->datos.cicloWhile.bloque = bloque;

    finalizarProduccion(parser);
    return nodo; // Devuelve el nodo WhileSent construido
}

// ForSent -> 'for' '(' ForInit ';' ExprOpt ';' ForPaso ')' Bloque
static Nodo *ForSent(Parser *parser) {
    iniciarProduccion(parser, "ForSent");

    // Obtener el token actual
    const Token *token = tokenActual(parser);
    
    if (token == NULL) {
        registrarError(parser, "se esperaba una estructura for");
        finalizarProduccion(parser);
        return NULL; // Error de sintaxis: se esperaba una estructura for
    }

    // Obtener la línea y columna del token actual para crear el nodo ForSent
    int linea = token->linea;
    int columna = token->columna;

    // Inicializa el nodo y sus campos en NULL
    Nodo *inicializacion = NULL;
    Nodo *condicion = NULL;
    Nodo *paso = NULL;
    Nodo *bloque = NULL;
    Nodo *nodo = NULL;

    // Consume 'for'
    esperar(parser, "RESERVADA", "for");

    // Verifica si está '('
    if (!esperarObligatorio(parser, "DELIMITADOR", "(")) {
        finalizarProduccion(parser);
        return NULL; // Error de sintaxis: se esperaba '('
    }

    // ForInit -> Inicialización del for
    inicializacion = ForInit(parser);

    // Verifica si está ';'
    if (!esperarObligatorio(parser, "DELIMITADOR", ";")) {
        goto error; 
    }

    // ExprOpt -> Condición opcional del for
    condicion = ExprOpt(parser);

    // Verifica si está ';'
    if (!esperarObligatorio(parser, "DELIMITADOR", ";")) {
        goto error;
    }

    // ForPaso -> Paso del for
    paso = ForPaso(parser);

    // Verifica si está ')'
    if (!esperarObligatorio(parser, "DELIMITADOR", ")")) {
        goto error;
    }

    // Bloque -> Bloque de sentencias del for
    bloque = Bloque(parser);

    if (bloque == NULL) {
        registrarError(parser, "se esperaba un bloque después de la estructura for");
        goto error; // Error de sintaxis: se esperaba un bloque
    }

    // Crear nodo de condición for
    nodo = crearNodo(NODO_FOR, linea, columna);

    if (nodo == NULL) {
        registrarError(parser, "no se pudo crear el nodo for");
        goto error;
    }

    // Asignar los nodos de inicialización, condición, paso y bloque al nodo ForSent
    nodo->datos.cicloFor.inicializacion = inicializacion;
    nodo->datos.cicloFor.condicion = condicion;
    nodo->datos.cicloFor.paso = paso;
    nodo->datos.cicloFor.bloque = bloque;

    finalizarProduccion(parser);
    return nodo; // Devuelve el nodo ForSent construido

// Manejo de errores: liberar los nodos creados antes de retornar NULL
error:
    liberarAST(inicializacion);
    liberarAST(condicion);
    liberarAST(paso);
    liberarAST(bloque);
    
    finalizarProduccion(parser);
    return NULL; // Error de sintaxis: se esperaba un bloque
}

// ForInit -> Decl | Asignacion | ε
static Nodo *ForInit(Parser *parser) {
    iniciarProduccion(parser, "ForInit");

    Nodo *nodo = NULL;

    // Verifica si el token actual es un tipo de dato para una declaración
    if (esLexema(parser, "RESERVADA", "int") || esLexema(parser, "RESERVADA", "float") || 
        esLexema(parser, "RESERVADA", "char") || esLexema(parser, "RESERVADA", "bool")) {
        nodo = Decl(parser); // Analiza la declaración
    }

    // Verifica si el token actual es un identificador u operador de incremento/decremento para una asignación
    else if (esTipo(parser, "ID") || esLexema(parser, "OPERADOR", "++") || esLexema(parser, "OPERADOR", "--")) {
        nodo = Asignacion(parser); // Analiza la asignación
    }

    // Si no se reconoce ninguna forma de inicialización, escribir ε para indicar que no hay inicialización
    else {
        escribirEpsilon(parser);
    }

    finalizarProduccion(parser);
    return nodo; // Devuelve el nodo de inicialización del for (o NULL si no hay inicialización)
}

// ExprOpt -> Expr | ε
static Nodo *ExprOpt(Parser *parser) {
    iniciarProduccion(parser, "ExprOpt");

    Nodo *nodo = NULL;

    // Expr -> Analiza la expresión
    if (!esLexema(parser, "DELIMITADOR", ";")) {
        nodo = Expr(parser); // Analiza la expresión

        if (nodo == NULL) {
            registrarError(parser, "se esperaba una expresión como condición del for");
        }
    }

    // Si no se reconoce una expresión, escribir ε para indicar que no hay condición
    else {
        escribirEpsilon(parser);
    }

    finalizarProduccion(parser);
    return nodo; // Devuelve el nodo de condición del for (o NULL si no hay condición)
}

// ForPaso -> Asignacion | ε
static Nodo *ForPaso(Parser *parser) {
    iniciarProduccion(parser, "ForPaso");

    Nodo *nodo = NULL;

    // Asignacion -> Analiza la asignación (Verifica si comienza con un identificador o un operador de incremento/decremento)
    if (esTipo(parser, "ID") || esLexema(parser, "OPERADOR", "++") || esLexema(parser, "OPERADOR", "--")) {
        nodo = Asignacion(parser); // Analiza la asignación
    }

    // Si no se reconoce una asignación, escribir ε para indicar que no hay paso
    else {
        escribirEpsilon(parser);
    }

    finalizarProduccion(parser);
    return nodo; // Devuelve el nodo de paso del for (o NULL si no hay paso)
}

// ScanfSent -> 'scanf' '(' CADENA ',' ListaDir ')'
static Nodo *ScanfSent(Parser *parser) {
    iniciarProduccion(parser, "ScanfSent");

    // Obtener el token actual
    const Token *token = tokenActual(parser);
    
    if (token == NULL) {
        registrarError(parser, "se esperaba una sentencia scanf");
        finalizarProduccion(parser);
        return NULL; // Error de sintaxis: se esperaba una sentencia scanf
    }

    // Obtener la línea y columna del token actual para crear el nodo ScanfSent
    int linea = token->linea;
    int columna = token->columna;

    // Inicializa el nodo y sus campos en NULL
    Nodo *nodo = NULL;
    ListaNodos variables = {0};
    const Token *formato = NULL;

    // Consumir 'scanf'
    esperar(parser, "RESERVADA", "scanf");

    // Verifica si está '('
    if (!esperarObligatorio(parser, "DELIMITADOR", "(")) {
        finalizarProduccion(parser);
        return NULL; // Error de sintaxis: se esperaba '('
    }

    // CADENA -> Obtener el token de cadena de formato
    formato = consumirTipo(parser, "CADENA");

    if (formato == NULL) {
        registrarError(parser, "se esperaba una cadena de formato en scanf");
        finalizarProduccion(parser);
        return NULL; // Error de sintaxis: se esperaba una cadena de formato
    }

    // Verifica si está ','
    if (!esperarObligatorio(parser, "DELIMITADOR", ",")) {
        finalizarProduccion(parser);
        return NULL; // Error de sintaxis: se esperaba ','
    }

    // ListaDir -> Lista de variables a leer
    variables = ListaDir(parser);

    if (variables.cantidad == 0) {
        registrarError(parser, "se esperaba al menos una variable en scanf");
        free(variables.items);
        finalizarProduccion(parser);
        return NULL; // Error de sintaxis: se esperaba al menos una variable
    }

    // Verifica si está ')'
    if (!esperarObligatorio(parser, "DELIMITADOR", ")")) {
        // Liberar las variables de la lista
        for (size_t i = 0; i < variables.cantidad; i++) {
            liberarAST(variables.items[i]);
        }
        free(variables.items);

        finalizarProduccion(parser);
        return NULL; // Error de sintaxis: se esperaba ')'
    }

    // Crear nodo de sentencia scanf
    nodo = crearNodo(NODO_SCANF, linea, columna);

    if (nodo == NULL) {
        registrarError(parser, "no se pudo crear el nodo Scanf");

        // Liberar las variables de la lista
        for (size_t i = 0; i < variables.cantidad; i++) {
            liberarAST(variables.items[i]);
        }
        free(variables.items);

        finalizarProduccion(parser);
        return NULL; // Error al crear el nodo Scanf
    }

    // Asignar la cadena de formato y la lista de variables al nodo ScanfSent
    nodo->datos.scanfNodo.formato = copiarTexto(formato->lexema);
    nodo->datos.scanfNodo.variables = variables;
    
    if (nodo->datos.scanfNodo.formato == NULL) {
        registrarError(parser, "no se pudo guardar la cadena de formato");
        liberarAST(nodo);
        nodo = NULL; // Error al copiar la cadena de formato
    }

    finalizarProduccion(parser);
    return nodo; // Devuelve el nodo ScanfSent construido
}

// ListaDir -> '&' ID ListaDirR
static ListaNodos ListaDir(Parser *parser) {
    iniciarProduccion(parser, "ListaDir");

    // Inicializa la lista de nodos vacía
    ListaNodos lista = {0};

    // Verifica si está '&'
    if (!esperarObligatorio(parser, "OPERADOR", "&")) {
        finalizarProduccion(parser);
        return lista; // Error de sintaxis: se esperaba '&'
    }

    // ID -> Obtener el token del identificador
    const Token *identificador = consumirTipo(parser, "ID");

    if (identificador == NULL) {
        registrarError(parser, "se esperaba un identificador después de '&'");
        finalizarProduccion(parser);
        return lista; // Error de sintaxis: se esperaba un identificador
    }

    // Crear un nodo para el ID
    Nodo *nodo = crearNodo(NODO_ID, identificador->linea, identificador->columna);

    if (nodo == NULL) {
        registrarError(parser, "no se pudo crear el nodo identificador");
        finalizarProduccion(parser);
        return lista; // Error al crear el nodo identificador
    }

    // Asignar el nombre del identificador al nodo
    nodo->datos.identificador.nombre = copiarTexto(identificador->lexema);

    if (nodo->datos.identificador.nombre == NULL) {
        registrarError(parser, "no se pudo copiar el nombre del identificador");
        liberarAST(nodo);
        finalizarProduccion(parser);
        return lista; // Error al copiar el nombre del identificador
    }

    // Agregar el ID a la lista de nodos
    if (!agregarNodo(&lista, nodo)) {
        registrarError(parser, "no se pudo agregar el identificador a la lista");
        liberarAST(nodo);
        finalizarProduccion(parser);
        return lista; // Error al agregar el identificador a la lista
    }

    // ListaDirR -> Lista de variables adicionales
    ListaNodos adicionales = ListaDirR(parser);

    // Agregar las variables adicionales a la lista de nodos
    for (size_t i = 0; i < adicionales.cantidad; i++) {
        if (!agregarNodo(&lista, adicionales.items[i])) {
            registrarError(parser, "no se pudo agregar una variable a la lista");

            // Liberar las variables adicionales que no se pudieron agregar
            for (size_t j = i; j < adicionales.cantidad; j++) {
                liberarAST(adicionales.items[j]);
            }

            break;
        }
    }

    free(adicionales.items); // Liberar la memoria de la lista de variables adicionales

    finalizarProduccion(parser);
    return lista; // Devuelve la lista de nodos construida
}

// ListaDirR -> ',' '&' ID ListaDirR | ε
static ListaNodos ListaDirR(Parser *parser) {
    iniciarProduccion(parser, "ListaDirR");

    // Inicializa la lista de nodos vacía
    ListaNodos lista = {0};
    int nivelInicial = parser->nivelArbol; // Guardar el nivel inicial del árbol para manejar la indentación

    // Mientras haya tokens que puedan iniciar una variable adicional, procesarlos
    while (esLexema(parser, "DELIMITADOR", ",")) {
        // Consume ','
        esperar(parser, "DELIMITADOR", ",");

        // Verifica si está '&'
        if (!esperarObligatorio(parser, "OPERADOR", "&")) {
            break; // Error de sintaxis: se esperaba '&'
        }

        // ID -> Obtener el token del identificador
        const Token *identificador = consumirTipo(parser, "ID");

        if (identificador == NULL) {
            registrarError(parser, "se esperaba un identificador después de '&'");
            break; // Error de sintaxis: se esperaba un identificador
        }

        // Crear un nodo para el ID
        Nodo *nodo = crearNodo(NODO_ID, identificador->linea, identificador->columna);

        if (nodo == NULL) {
            registrarError(parser, "no se pudo crear el nodo identificador");
            break; // Error al crear el nodo identificador
        }

        // Asignar el nombre del identificador al nodo
        nodo->datos.identificador.nombre = copiarTexto(identificador->lexema);

        if (nodo->datos.identificador.nombre == NULL) {
            registrarError(parser, "no se pudo copiar el nombre del identificador");
            liberarAST(nodo);
            break; // Error al copiar el nombre del identificador
        }

        // Agregar el ID a la lista de nodos
        if (!agregarNodo(&lista, nodo)) {
            registrarError(parser, "no se pudo agregar el identificador a la lista");
            liberarAST(nodo);
            break; // Error al agregar el identificador a la lista
        }

        // ListaDirR -> Lista de variables adicionales
        iniciarProduccion(parser, "ListaDirR");
    }

    // Escribir ε para indicar el final de la lista de variables adicionales
    escribirEpsilon(parser);

    parser->nivelArbol = nivelInicial; // Restaurar el nivel de indentación al nivel inicial

    finalizarProduccion(parser);
    return lista; // Devuelve la lista de nodos construida
}

// PrintfSent -> 'printf' '(' CADENA PrintfArgs ')'
static Nodo *PrintfSent(Parser *parser) {
    iniciarProduccion(parser, "PrintfSent");

    // Inicializa el nodo, lista de argumentos y token de formato en NULL
    Nodo *nodo = NULL;
    ListaNodos argumentos = {0};
    const Token *formato = NULL;

    // Verifica si el token actual es 'printf'
    if (!esperarObligatorio(parser, "RESERVADA", "printf")) {
        goto error; // Error de sintaxis: se esperaba 'printf'
    }

    // Verifica si el token actual es '('
    if (!esperarObligatorio(parser, "DELIMITADOR", "(")) {
        goto error; // Error de sintaxis: se esperaba '('
    }

    // Obtener el token de la cadena de formato
    formato = consumirTipo(parser, "CADENA");

    if (formato == NULL) {
        registrarError(parser, "se esperaba una cadena de formato en printf");
        goto error; // Error de sintaxis: se esperaba una cadena
    }

    // Crear un nodo para la sentencia printf
    nodo = crearNodo(NODO_PRINTF, formato->linea, formato->columna);

    if (nodo == NULL) {
        registrarError(parser, "no se pudo crear el nodo Printf");
        goto error; // Error al crear el nodo Printf
    }

    // PrintfArgs -> Lista de argumentos opcional
    argumentos = PrintfArgs(parser);

    // Verifica si el token actual es ')'
    if (!esperarObligatorio(parser, "DELIMITADOR", ")")) {
        goto error; // Error de sintaxis: se esperaba ')'
    }

    // Asignar la cadena de formato y la lista de argumentos al nodo PrintfSent
    nodo->datos.printfNodo.formato = copiarTexto(formato->lexema);
    nodo->datos.printfNodo.argumentos = argumentos;

    finalizarProduccion(parser);
    return nodo; // Devuelve el nodo PrintfSent construido

error:
    free(argumentos.items); // Liberar la memoria de la lista de argumentos

    finalizarProduccion(parser);
    return NULL; // Error de sintaxis: se esperaba un bloque
}

// PrintfArgs -> ',' Expr PrintfArgs | ε
static ListaNodos PrintfArgs(Parser *parser) {
    iniciarProduccion(parser, "PrintfArgs");

    // Inicializa la lista de argumentos vacía
    ListaNodos argumentos = {0};

    // Mientras haya tokens que puedan iniciar un argumento adicional, procesarlos
    while (esperar(parser, "DELIMITADOR", ",")) {
        // Expr -> Analiza la expresión del argumento
        Nodo *argumento = Expr(parser);

        if (argumento == NULL) {
            registrarError(parser, "se esperaba una expresión como argumento de printf");
            break; // Error de sintaxis: se esperaba una expresión
        }

        // Agregar el argumento a la lista de argumentos
        if (!agregarNodo(&argumentos, argumento)) {
            registrarError(parser, "no se pudo agregar el argumento de printf");
            break; // Error al agregar el argumento a la lista
        }
    }

    // Si no se reconoce ningún argumento, escribir ε para indicar que no hay argumentos
    if (argumentos.cantidad == 0) {
        escribirEpsilon(parser);
    }

    finalizarProduccion(parser);
    return argumentos; // Devuelve la lista de argumentos construida
}

// Expr -> OrE
static Nodo *Expr(Parser *parser) {
    iniciarProduccion(parser, "Expr");

    // Expr -> OrE -> Analiza la expresión lógica OR
    Nodo *nodo = OrE(parser);

    finalizarProduccion(parser);
    return nodo; // Devuelve el nodo de la expresión construida
}

// OrE -> AndE OrR
static Nodo *OrE(Parser *parser) {
    iniciarProduccion(parser, "OrE");

    // OrE -> AndE -> Analiza la expresión lógica AND
    Nodo *izquierda = AndE(parser);

    if (izquierda == NULL) {
        finalizarProduccion(parser);
        return NULL; // Error de sintaxis
    }

    // OrR -> Resto de la expresión OR
    Nodo *nodo = OrR(parser, izquierda);

    finalizarProduccion(parser);
    return nodo; // Devuelve el nodo de la expresión OR construida
}

// OrR -> '||' AndE OrER | ε
static Nodo *OrR(Parser *parser, Nodo *izquierda) {
    iniciarProduccion(parser, "OrR");

    // Mientras haya un operador lógico OR, procesarlo
    while (esLexema(parser, "OPERADOR", "||")) {
        const Token *operador = tokenActual(parser);

        esperar(parser, "OPERADOR", "||"); // Consume '||'

        // AndE -> Analiza la expresión derecha
        Nodo *derecha = AndE(parser);

        if (derecha == NULL) {
            registrarError(parser, "se esperaba una expresión después de '||'");
            liberarAST(izquierda); // Libera lo construido hasta ahora
            finalizarProduccion(parser);
            return NULL; // Error de sintaxis: se esperaba una expresión
        }

        // Crear un nodo para la operación binaria
        Nodo *nuevo = crearNodo(NODO_BIN_OP, operador->linea, operador->columna);

        if (nuevo == NULL) {
            registrarError(parser, "no se pudo crear el nodo de operación ||");
            liberarAST(izquierda);
            liberarAST(derecha);
            finalizarProduccion(parser);
            return NULL; // Error al crear el nodo de operación
        }

        // Asignar el operador y los operandos al nodo
        nuevo->datos.binOp.operador = copiarTexto("||");
        nuevo->datos.binOp.izquierda = izquierda;
        nuevo->datos.binOp.derecha = derecha;

        // El nodo izquierdo ahora es el nuevo nodo creado
        izquierda = nuevo;
    }

    // Si no se reconoce ningún operador OR, escribir ε para indicar que no hay más operadores
    if (izquierda == NULL && !esLexema(parser, "OPERADOR", "||")) {
        escribirEpsilon(parser);
    }

    finalizarProduccion(parser);
    return izquierda; // Devuelve el nodo de la expresión OR construida
}

// AndE -> EqE AndR
static Nodo *AndE(Parser *parser) {
    iniciarProduccion(parser, "AndE");

    // AndE -> EqE -> Analiza la expresión de igualdad
    Nodo *izquierda = EqE(parser);

    if (izquierda == NULL) {
        finalizarProduccion(parser);
        return NULL; // Error de sintaxis
    }

    // AndR -> Resto de la expresión AND
    Nodo *nodo = AndR(parser, izquierda);

    finalizarProduccion(parser);
    return nodo; // Devuelve el nodo de la expresión AND construida
}

// AndR -> '&&' EqE AndR | ε
static Nodo *AndR(Parser *parser, Nodo *izquierda) {
    iniciarProduccion(parser, "AndR");

    // Mientras haya un operador lógico AND, procesarlo
    while (esLexema(parser, "OPERADOR", "&&")) {
        const Token *operador = tokenActual(parser);

        esperar(parser, "OPERADOR", "&&"); // Consume '&&'

        // EqE -> Analiza la expresión derecha
        Nodo *derecha = EqE(parser);

        if (derecha == NULL) {
            registrarError(parser, "se esperaba una expresión después de '&&'");
            liberarAST(izquierda); // Libera lo construido hasta ahora
            finalizarProduccion(parser);
            return NULL; // Error de sintaxis: se esperaba una expresión
        }

        // Crear un nodo para la operación binaria
        Nodo *nuevo = crearNodo(NODO_BIN_OP, operador->linea, operador->columna);

        if (nuevo == NULL) {
            registrarError(parser, "no se pudo crear el nodo de operación &&");
            liberarAST(izquierda);
            liberarAST(derecha);
            finalizarProduccion(parser);
            return NULL; // Error al crear el nodo de operación
        }

        // Asignar el operador y los operandos al nodo
        nuevo->datos.binOp.operador = copiarTexto("&&");
        nuevo->datos.binOp.izquierda = izquierda;
        nuevo->datos.binOp.derecha = derecha;

        // El nodo izquierdo ahora es el nuevo nodo creado
        izquierda = nuevo;
    }

    // Si no se reconoce ningún operador AND, escribir ε para indicar que no hay más operadores
    if (izquierda == NULL && !esLexema(parser, "OPERADOR", "&&")) {
        escribirEpsilon(parser);
    }

    finalizarProduccion(parser);
    return izquierda; // Devuelve el nodo de la expresión AND construida
}

// EqE -> RelE EqR
static Nodo *EqE(Parser *parser) {
    iniciarProduccion(parser, "EqE");

    // EqE -> RelE -> Analiza la expresión relacional
    Nodo *izquierda = RelE(parser);

    if (izquierda == NULL) {
        finalizarProduccion(parser);
        return NULL; // Error de sintaxis
    }

    // EqR -> Resto de la expresión de igualdad
    Nodo *nodo = EqR(parser, izquierda);

    finalizarProduccion(parser);
    return nodo; // Devuelve el nodo de la expresión de igualdad construida
}

// EqR -> ('==' | '!=') RelE EqR | ε
static Nodo *EqR(Parser *parser, Nodo *izquierda) {
    iniciarProduccion(parser, "EqR");

    // Mientras haya un operador de igualdad, procesarlo
    while (esLexema(parser, "OPERADOR", "==") || esLexema(parser, "OPERADOR", "!=")) {
        const Token *operador = tokenActual(parser);
        char *lexema = copiarTexto(operador->lexema);

        esperar(parser, "OPERADOR", operador->lexema); // Consume el operador de igualdad

        // RelE -> Analiza la expresión relacional derecha
        Nodo *derecha = RelE(parser);

        if (derecha == NULL) {
            registrarError(parser, "se esperaba una expresión después del operador de igualdad");
            free(lexema);
            liberarAST(izquierda); // Libera lo construido hasta ahora
            finalizarProduccion(parser);
            return NULL; // Error de sintaxis: se esperaba una expresión
        }

        // Crear un nodo para la operación binaria
        Nodo *nuevo = crearNodo(NODO_BIN_OP, operador->linea, operador->columna);

        if (nuevo == NULL) {
            registrarError(parser, "no se pudo crear el nodo de igualdad");
            free(lexema);
            liberarAST(izquierda);
            liberarAST(derecha);
            finalizarProduccion(parser);
            return NULL; // Error al crear el nodo de igualdad
        }

        // Asignar el operador y los operandos al nodo
        nuevo->datos.binOp.operador = lexema; // El nodo se queda con la copia
        nuevo->datos.binOp.izquierda = izquierda;
        nuevo->datos.binOp.derecha = derecha;

        // El nodo izquierdo ahora es el nuevo nodo creado
        izquierda = nuevo;
    }

    // Si no se reconoce ningún operador de igualdad, escribir ε para indicar que no hay más operadores
    if (!esLexema(parser, "OPERADOR", "==") && !esLexema(parser, "OPERADOR", "!=")) {
        escribirEpsilon(parser);
    }

    finalizarProduccion(parser);
    return izquierda; // Devuelve el nodo de la expresión de igualdad construida
}

// RelE -> AddE RelR
static Nodo *RelE(Parser *parser) {
    iniciarProduccion(parser, "RelE");

    // RelE -> AddE -> Analiza la expresión aditiva
    Nodo *izquierda = AddE(parser);

    if (izquierda == NULL) {
        finalizarProduccion(parser);
        return NULL; // Error de sintaxis
    }

    // RelR -> Resto de la expresión relacional
    Nodo *nodo = RelR(parser, izquierda);

    finalizarProduccion(parser);
    return nodo; // Devuelve el nodo de la expresión relacional construida
}

// RelR -> ('<' | '>' | '<=' | '>=') AddE RelR | ε
static Nodo *RelR(Parser *parser, Nodo *izquierda) {
    iniciarProduccion(parser, "RelR");

    // Mientras haya un operador relacional, procesarlo
    while (esLexema(parser, "OPERADOR", "<") || esLexema(parser, "OPERADOR", ">") ||
    esLexema(parser, "OPERADOR", "<=") || esLexema(parser, "OPERADOR", ">=")) {
        const Token *operador = tokenActual(parser);
        const char *lexema = operador->lexema;

        esperar(parser, "OPERADOR", lexema); // Consume el operador relacional

        // AddE -> Analiza la expresión aditiva derecha
        Nodo *derecha = AddE(parser);

        if (derecha == NULL) {
            registrarError(parser, "se esperaba una expresión después del operador relacional");
            liberarAST(izquierda); // Libera lo construido hasta ahora
            finalizarProduccion(parser);
            return NULL; // Error de sintaxis: se esperaba una expresión
        }

        // Crear un nodo para la operación binaria
        Nodo *nuevo = crearNodo(NODO_BIN_OP, operador->linea, operador->columna);

        if (nuevo == NULL) {
            registrarError(parser, "no se pudo crear el nodo relacional");
            liberarAST(izquierda);
            liberarAST(derecha);
            finalizarProduccion(parser);
            return NULL; // Error al crear el nodo relacional
        }

        // Asignar el operador y los operandos al nodo
        nuevo->datos.binOp.operador = copiarTexto(lexema);
        nuevo->datos.binOp.izquierda = izquierda;
        nuevo->datos.binOp.derecha = derecha;

        // El nodo izquierdo ahora es el nuevo nodo creado
        izquierda = nuevo;
    }

    // Si no se reconoce ningún operador relacional, escribir ε para indicar que no hay más operadores
    if (!esLexema(parser, "OPERADOR", "<") && !esLexema(parser, "OPERADOR", ">") && 
    !esLexema(parser, "OPERADOR", "<=") && !esLexema(parser, "OPERADOR", ">=")) {
        escribirEpsilon(parser);
    }

    finalizarProduccion(parser);
    return izquierda; // Devuelve el nodo de la expresión relacional construida
}

// AddE -> MulE AddR
static Nodo *AddE(Parser *parser) {
    iniciarProduccion(parser, "AddE");

    // AddE -> MulE -> Analiza la expresión multiplicativa
    Nodo *izquierda = MulE(parser);

    if (izquierda == NULL) {
        finalizarProduccion(parser);
        return NULL; // Error de sintaxis
    }

    // AddR -> Resto de la expresión aditiva
    Nodo *nodo = AddR(parser, izquierda);

    finalizarProduccion(parser);
    return nodo; // Devuelve el nodo de la expresión aditiva construida
}

// AddR -> ('+' | '-') MulE AddR | ε
static Nodo *AddR(Parser *parser, Nodo *izquierda) {
    iniciarProduccion(parser, "AddR");

    // Mientras haya un operador aditivo, procesarlo
    while (esLexema(parser, "OPERADOR", "+") || esLexema(parser, "OPERADOR", "-")) {
        const Token *operador = tokenActual(parser);
        const char *lexema = operador->lexema;

        esperar(parser, "OPERADOR", lexema); // Consume el operador aditivo

        // MulE -> Analiza la expresión multiplicativa derecha
        Nodo *derecha = MulE(parser);

        if (derecha == NULL) {
            registrarError(parser, "se esperaba una expresión después del operador aritmético");
            liberarAST(izquierda); // Libera lo construido hasta ahora
            finalizarProduccion(parser);
            return NULL;
        }

        // Crear un nodo para la operación binaria
        Nodo *nuevo = crearNodo(NODO_BIN_OP, operador->linea, operador->columna);

        if (nuevo == NULL) {
            registrarError(parser, "no se pudo crear el nodo de suma o resta");
            liberarAST(izquierda);
            liberarAST(derecha);
            finalizarProduccion(parser);
            return NULL;
        }

        // Asignar el operador y los operandos al nodo
        nuevo->datos.binOp.operador = copiarTexto(lexema);
        nuevo->datos.binOp.izquierda = izquierda;
        nuevo->datos.binOp.derecha = derecha;

        // El nodo izquierdo ahora es el nuevo nodo creado
        izquierda = nuevo;
    }

    // Si no se reconoce ningún operador aditivo, escribir ε para indicar que no hay más operadores
    if (!esLexema(parser, "OPERADOR", "+") && !esLexema(parser, "OPERADOR", "-")) {
        escribirEpsilon(parser);
    }

    finalizarProduccion(parser);
    return izquierda; // Devuelve el nodo de la expresión aditiva construida
}

// MulE -> UnE MulR
static Nodo *MulE(Parser *parser) {
    iniciarProduccion(parser, "MulE");

    // MulE -> UnE -> Analiza la expresión unaria
    Nodo *izquierda = UnE(parser);

    if (izquierda == NULL) {
        finalizarProduccion(parser);
        return NULL; // Error de sintaxis
    }

    // MulR -> Resto de la expresión multiplicativa
    Nodo *nodo = MulR(parser, izquierda);

    finalizarProduccion(parser);
    return nodo; // Devuelve el nodo de la expresión multiplicativa construida
}

// MulR -> ('*' | '/' | '%') UnE MulR | ε
static Nodo *MulR(Parser *parser, Nodo *izquierda) {
    iniciarProduccion(parser, "MulR");

    // Mientras haya un operador multiplicativo, procesarlo
    while (esLexema(parser, "OPERADOR", "*") || esLexema(parser, "OPERADOR", "/") || esLexema(parser, "OPERADOR", "%")) {
        const Token *operador = tokenActual(parser);
        const char *lexema = operador->lexema;

        esperar(parser, "OPERADOR", lexema); // Consume el operador multiplicativo

        // UnE -> Analiza la expresión unaria derecha
        Nodo *derecha = UnE(parser);

        if (derecha == NULL) {
            registrarError(parser, "se esperaba una expresión después del operador multiplicativo");
            liberarAST(izquierda); // Libera lo construido hasta ahora
            finalizarProduccion(parser);
            return NULL; // Error de sintaxis: se esperaba una expresión
        }

        // Crear un nodo para la operación binaria
        Nodo *nuevo = crearNodo(NODO_BIN_OP, operador->linea, operador->columna);

        if (nuevo == NULL) {
            registrarError(parser, "no se pudo crear el nodo multiplicativo");
            liberarAST(izquierda);
            liberarAST(derecha);
            finalizarProduccion(parser);
            return NULL;
        }

        // Asignar el operador y los operandos al nodo
        nuevo->datos.binOp.operador = copiarTexto(lexema);
        nuevo->datos.binOp.izquierda = izquierda;
        nuevo->datos.binOp.derecha = derecha;

        // El nodo izquierdo ahora es el nuevo nodo creado
        izquierda = nuevo;
    }

    // Si no se reconoce ningún operador multiplicativo, escribir ε para indicar que no hay más operadores
    if (!esLexema(parser, "OPERADOR", "*") && !esLexema(parser, "OPERADOR", "/") && !esLexema(parser, "OPERADOR", "%")) {
        escribirEpsilon(parser);
    }

    finalizarProduccion(parser);
    return izquierda; // Devuelve el nodo de la expresión multiplicativa construida
}

// UnE -> '!' UnE | '-' UnE | Prim
static Nodo *UnE(Parser *parser) {
    iniciarProduccion(parser, "UnE");

    // Inicializar nodo
    Nodo *nodo = NULL;

    // Verifica si el token actual es un operador unario
    if (esLexema(parser, "OPERADOR", "!") || esLexema(parser, "OPERADOR", "-")) {
        const Token *operador = tokenActual(parser);
        const char *lexema = operador->lexema;

        esperar(parser, "OPERADOR", lexema); // Consume el operador unario

        // UnE -> Analiza la expresión unaria derecha
        Nodo *operando = UnE(parser);

        if (operando == NULL) {
            registrarError(parser, "se esperaba una expresión después del operador unario");
            finalizarProduccion(parser);
            return NULL; // Error de sintaxis: se esperaba una expresión
        }

        // Crear un nodo para la operación unaria
        nodo = crearNodo(NODO_UN_OP, operador->linea, operador->columna);

        if (nodo == NULL) {
            registrarError(parser, "no se pudo crear el nodo unario");
            finalizarProduccion(parser);
            return NULL; // Error al crear el nodo unario
        }

        // Asignar el operador y el operando al nodo
        nodo->datos.unOp.operador = copiarTexto(lexema);
        nodo->datos.unOp.operando = operando;
    } else {
        // Prim -> Analiza la expresión primaria
        nodo = Prim(parser);
    }

    finalizarProduccion(parser);
    return nodo; // Devuelve el nodo de la expresión unaria construida
}

// Prim -> ID | NUM_ENT | NUM_REAL | CHAR_LIT | 'true' | 'false' | '(' Expr ')'
static Nodo *Prim(Parser *parser) {
    iniciarProduccion(parser, "Prim");

    // Inicializar nodo y obtener el token actual
    Nodo *nodo = NULL;
    const Token *token = tokenActual(parser);

    if (token == NULL) {
        registrarError(parser, "se esperaba una expresión");
        finalizarProduccion(parser);
        return NULL; // Error de sintaxis: se esperaba una expresión
    }

    // ID
    if (esTipo(parser, "ID")) {
        token = consumirTipo(parser, "ID");

        // Crear un nodo para el identificador
        nodo = crearNodo(NODO_ID, token->linea, token->columna);

        if (nodo != NULL) {
            nodo->datos.identificador.nombre = copiarTexto(token->lexema);
        }
    }

    // NUM_ENT
    else if (esTipo(parser, "NUM_ENT")) {
        token = consumirTipo(parser, "NUM_ENT");

        // Crear un nodo para el número entero
        nodo = crearNodo(NODO_LIT, token->linea, token->columna);

        if (nodo != NULL) {
            nodo->datos.literal.tipoDato = TIPO_INT;
            nodo->datos.literal.valor = copiarTexto(token->lexema);
        }
    }

    // NUM_REAL
    else if (esTipo(parser, "NUM_REAL")) {
        token = consumirTipo(parser, "NUM_REAL");

        // Crear un nodo para el número real
        nodo = crearNodo(NODO_LIT, token->linea, token->columna);

        if (nodo != NULL) {
            nodo->datos.literal.tipoDato = TIPO_FLOAT;
            nodo->datos.literal.valor = copiarTexto(token->lexema);
        }
    }

    // CHAR_LIT
    else if (esTipo(parser, "CHAR_LIT")) {
        token = consumirTipo(parser, "CHAR_LIT");

        // Crear un nodo para el literal de carácter
        nodo = crearNodo(NODO_LIT, token->linea, token->columna);

        if (nodo != NULL) {
            nodo->datos.literal.tipoDato = TIPO_CHAR;
            nodo->datos.literal.valor = copiarTexto(token->lexema);
        }
    }

    // 'true' o 'false'
    else if (esLexema(parser, "RESERVADA", "true") || esLexema(parser, "RESERVADA", "false")) {
        token = tokenActual(parser);
        esperar(parser, "RESERVADA", token->lexema); // Consume booleano

        // Crear un nodo para el literal booleano
        nodo = crearNodo(NODO_LIT, token->linea, token->columna);

        if (nodo != NULL) {
            nodo->datos.literal.tipoDato = TIPO_BOOL;
            nodo->datos.literal.valor = copiarTexto(token->lexema);
        }
    }

    // '(' Expr ')'
    else if (esperar(parser, "DELIMITADOR", "(")) {
        // Expr -> Analiza la expresión dentro de los paréntesis
        nodo = Expr(parser);

        if (nodo == NULL) {
            registrarError(parser, "se esperaba una expresión dentro de los paréntesis");
        }

        if (!esperarObligatorio(parser, "DELIMITADOR", ")")) {
            finalizarProduccion(parser);
            return NULL; // Error de sintaxis: se esperaba ')'
        }
    }

    // Si no se reconoce ninguna forma de expresión, registrar un error
    else {
        registrarError(parser, "se esperaba una expresión primaria válida");
    }

    // Si no se pudo crear el nodo, registrar un error
    if (nodo == NULL && (esTipo(parser, "ID") || esTipo(parser, "NUM_ENT") || esTipo(parser, "NUM_REAL") ||
        esTipo(parser, "CHAR_LIT") || esLexema(parser, "RESERVADA", "true") || esLexema(parser, "RESERVADA", "false") ||
        esLexema(parser, "DELIMITADOR", "("))) {
        registrarError(parser, "no se pudo crear el nodo de expresión primaria");
    }

    finalizarProduccion(parser);
    return nodo; // Devuelve el nodo de la expresión primaria construida
}

/* ------------------------------------------------------------------ */
/* Función Principal                                                  */
/* ------------------------------------------------------------------ */

void ejecutarParser(const ListaTokens *tokens, ListaErrores *errores, Nodo **ast, const char *ruta) {
    // Verificar que el puntero ast no sea NULL
    if (ast == NULL) {
        fprintf(stderr, "Error: el puntero ast no puede ser NULL.\n");
        return;
    }

    // Verificar que los parámetros no sean NULL
    if (tokens == NULL || errores == NULL || ruta == NULL) {
        fprintf(stderr, "Error: parámetros inválidos para ejecutarParser.\n");
        return;
    }

    // Abrir el archivo de salida para el árbol sintáctico
    FILE *archivoArbol = fopen(ruta, "w");

    if (archivoArbol == NULL) {
        fprintf(stderr, "Error: no se pudo abrir el archivo de salida para el árbol sintáctico: %s\n", ruta);
        return;
    }

    // Inicializar el parser
    Parser parser = {
        .tokens = tokens,
        .errores = errores,
        .actual = 0,
        .archivoArbol = archivoArbol,
        .nivelArbol = 0,
        .totalErrores = 0,
    };

    // Almacenar cantidad de errores del lexer
    int erroresIniciales = errores->cantidad;
    int descartadosIniciales = errores->descartados;

    // Ejecutar el parser
    Nodo *raiz = NULL;

    if (tokens->cantidad > 0) {
        raiz = Programa(&parser); // Inicia el análisis sintáctico desde la regla principal
    } else {
        fprintf(stderr, "Error: no hay tokens para analizar.\n");
    }

    // Verificar que se llegó al final de los tokens
    if (raiz != NULL && !esLexema(&parser, "FIN", "FIN")) {
        registrarError(&parser, "se esperaba el final del archivo (nada puede ir después del cierre de main)");
    }

    // Cerrar el archivo de salida para el árbol de derivación
    if (fclose(archivoArbol) != 0) {
        fprintf(stderr, "Error: no se pudo cerrar el archivo de salida para el árbol de derivación: %s\n", ruta);
    }

    // Verificar si hubo errores de sintaxis
    int erroresSintaxis = errores->cantidad > erroresIniciales || errores->descartados > descartadosIniciales;

    // Si no se contruyó el AST o hubo errores, libera el AST y establece el puntero a NULL
    if (raiz == NULL || erroresSintaxis || parser.totalErrores > 0) {
        liberarAST(raiz);
        *ast = NULL;
        remove(ruta); // Un árbol incompleto no es un árbol de derivación válido
        return;
    }

    // Si se construyó el AST correctamente, asignarlo al puntero proporcionado
    *ast = raiz;
}
