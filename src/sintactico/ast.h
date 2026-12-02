#ifndef AST_H
#define AST_H

#include <stddef.h>

// Tipos de nodos del AST
typedef enum {
    NODO_PROGRAMA,
    NODO_INCLUDE,
    NODO_BLOQUE,

    NODO_DECL,
    NODO_VARIABLE,
    NODO_ASIG,
    NODO_INC_DEC,       // Incremento / Decremento

    NODO_IF,
    NODO_WHILE,
    NODO_FOR,

    NODO_SCANF,
    NODO_PRINTF,
    NODO_RETURN,

    NODO_BIN_OP,        // Operación binaria
    NODO_UN_OP,         // Operación unaria

    NODO_ID,
    NODO_LIT            // Literal
} TipoNodo;

// Tipos de datos de las variables y literales
typedef enum {
    TIPO_INT,
    TIPO_FLOAT,
    TIPO_CHAR,
    TIPO_BOOL,
    TIPO_STRING
} TipoDato;

// Lista dinámica de nodos
typedef struct {
    struct Nodo **items;
    size_t cantidad;
    size_t capacidad;
} ListaNodos;

// Nodo principal del AST
typedef struct Nodo {
    TipoNodo tipo;
    int linea;
    int columna;

    // Datos específicos según el tipo de nodo
    union {
        // Programa -> ListaInc 'int' 'main' '(' ParamOpt ')' Bloque
        struct {
            ListaNodos includes;
            struct Nodo *bloque;
        } programa;

        // Directiva INCLUDE -> '#include' '<' STRING '>' | '#include' '"' STRING '"'
        struct {
            char *nombre;
        } include;

        // Bloque de sentencias -> '{' ListaSentencias '}'
        struct {
            ListaNodos sentencias;
        } bloque;

        // Declaración de variables -> Tipo DeclItem ListaDeclR
        struct {
            TipoDato tipoDato;
            ListaNodos variables;
        } declaracion;

        // Variable individual -> ID InitOpt
        struct {
            char *nombre;
            struct Nodo *inicializador;
        } variable;

        // Asignación -> ID AsigResto
        struct {
            char *nombre;
            char *operador;         // OpAsig -> '=' | '+=' | '-=' | '*=' | '/='
            struct Nodo *expresion;
        } asignacion;

        // Incremento / decremento -> '++' | '--'
        struct {
            char *nombre;
            char *operador;
        } incDec;

        // Condicional if/else -> 'if' '(' Expr ')' Bloque ElseOpt
        struct {
            struct Nodo *condicion;
            struct Nodo *bloqueIf;
            struct Nodo *bloqueElse;
        } condicional;

        // Ciclo while -> 'while' '(' Expr ')' Bloque
        struct {
            struct Nodo *condicion;
            struct Nodo *bloque;
        } cicloWhile;

        // Ciclo for -> 'for' '(' ForInit ';' ExprOpt ';' ForPaso ')' Bloque
        struct {
            struct Nodo *inicializacion;
            struct Nodo *condicion;
            struct Nodo *paso;
            struct Nodo *bloque;
        } cicloFor;

        // scanf -> 'scanf' '(' CADENA ',' ListaDir ')'
        struct {
            char *formato;
            ListaNodos variables;
        } scanfNodo;

        // printf -> 'printf' '(' CADENA ',' PrintfArgs ')'
        struct {
            char *formato;
            ListaNodos argumentos;
        } printfNodo;

        // return -> 'return' Expr ';'
        struct {
            struct Nodo *expresion;
        } retorno;

        // Operación binaria
        struct {
            char *operador;
            struct Nodo *izquierda;
            struct Nodo *derecha;
        } binOp;

        // Operación unaria -> '!' UnE | '-' UnE
        struct {
            char *operador;
            struct Nodo *operando;
        } unOp;

        // Identificador
        struct {
            char *nombre;
        } identificador;

        // Literal
        struct {
            TipoDato tipoDato;
            char *valor;
        } literal;

    } datos;

} Nodo;

Nodo *crearNodo(TipoNodo tipo, int linea, int columna);

// Agrega un nodo a lista de nodos
int agregarNodo(ListaNodos *lista, Nodo *nodo);

// Copia un texto a una nueva ubicación en memoria
char *copiarTexto(const char *texto);

// Libera la memoria del AST
void liberarAST(Nodo *raiz);

// Exportación del AST a un archivo DOT para visualización Graphviz
int exportarASTDot(const Nodo *raiz, const char *ruta);

#endif
