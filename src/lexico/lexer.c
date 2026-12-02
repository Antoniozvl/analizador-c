/* lexer.c - Analizador léxico para el subconjunto de C del proyecto

IDEA GENERAL
------------
El lexer recorre el código carácter por carácter con un "cursor" (pos).
En cada vuelta del ciclo principal mira el carácter actual y decide qué tipo de token empieza ahí:

     espacio            -> se salta
     // o / *           -> comentario, se salta
     letra o _          -> identificador o palabra reservada
     dígito (o .dígito) -> número
     "                  -> cadena
     '                  -> carácter
     #                  -> #include
     cualquier otro     -> operador, delimitador o carácter no reconocido

Cada función de abajo (identificador, numero, cadena...) consume exactamente los caracteres de un token y lo guarda en la lista con su línea y columna.
Si hay un error, lo reporta y sigue leyendo, así se encuentran varios errores en una sola corrida.

LÍNEA Y COLUMNA
---------------
Solo la función avanzar() mueve el cursor, y es la única que actualiza linea y col. Así nunca se desajustan. Ambas empiezan en 1. */

#include "lexico/lexer.h"

#include <ctype.h>          // Clasificación de caracteres
#include <stdio.h>          // Funciones de entrada/salida
#include <string.h>         // Trabajo con cadenas y memoria

/* ------------------------------------------------------------------ */
/* Tablas                                                             */
/* ------------------------------------------------------------------ */

// Palabras reservadas. Termina en NULL
static const char *const RESERVADAS[] = {
    "int", "float", "char", "bool", "void", "if", "else", "while", "for", "return", "main", "scanf", "printf", "true", "false", NULL};

// Operadores de 2 caracteres. Se prueban ANTES que los de 1 para cumplir la regla del lexema más largo (<= se reconoce completo, no como < y =)
static const char *const OPERADORES_2[] = {
    "+=", "-=", "*=", "/=", "++", "--", "<=", ">=", "==", "!=", "&&", "||", NULL};

// Operadores de 1 carácter y delimitadores
static const char OPERADORES_1[]   = "=+-*/%<>!&";
static const char DELIMITADORES[]  = ",;(){}";

/* ------------------------------------------------------------------ */
/* Estado del lexer                                                   */
/* ------------------------------------------------------------------ */

// Todo lo que el lexer necesita recordar mientras lee. Se pasa por puntero a todas las funciones para no usar variables globales
typedef struct {
    const char *s;          // Código fuente completo
    size_t pos;             // Posición del cursor dentro de s
    int linea;              // Línea actual (empieza en 1)
    int col;                // Columna actual (empieza en 1)
    ListaTokens *tokens;    // Lista de tokens generados
    ListaErrores *errores;  // Lista de errores encontrados
    int desbordado;         // 1 si ya se avisó que se llenó la lista de tokens
} Lexer;

/* ------------------------------------------------------------------ */
/* Utilidades de lectura                                              */
/* ------------------------------------------------------------------ */

// ¿Ya se acabó el código? (el texto termina en '\0')
static int fin(const Lexer *lx) { return lx->s[lx->pos] == '\0'; }

// Carácter donde está el cursor (sin moverlo). '\0' si ya terminó
static char actual(const Lexer *lx) { return lx->s[lx->pos]; }

// Carácter siguiente al actual (sin moverlo). '\0' si no hay
static char siguiente(const Lexer *lx) {
    return fin(lx) ? '\0' : lx->s[lx->pos + 1];
}

/* ¿El cursor está al final de la línea (o del archivo)?
Se usa para detectar cadenas y caracteres sin cerrar. */
static int finDeLinea(const Lexer *lx) {
    char c = actual(lx);
    return c == '\0' || c == '\n' || c == '\r';
}

/* Mueve el cursor un byte y actualiza línea y columna. Devuelve el byte leído.
- Un salto de línea sube la línea y reinicia la columna a 1.
- Los bytes de continuación UTF-8 (10xxxxxx) NO suman columna, así una "ñ" o una tilde ocupa una sola columna aunque use 2 bytes.
Solo se debe llamar si !fin(lx). */
static char avanzar(Lexer *lx) {
    char c = lx->s[lx->pos++];
    if (c == '\n') {
        lx->linea++;
        lx->col = 1;
    } else if (((unsigned char)c & 0xC0) != 0x80) {
        lx->col++;
    }
    return c;
}

// Consume un carácter completo: 1 byte ASCII o una secuencia UTF-8.
static void avanzarCaracter(Lexer *lx) {
    avanzar(lx);
    while (((unsigned char)actual(lx) & 0xC0) == 0x80) avanzar(lx);
}

/* ------------------------------------------------------------------ */
/* Utilidades de salida                                               */
/* ------------------------------------------------------------------ */

/* Guarda un token en la lista
  texto/largo : el lexema (no necesita terminar en '\0', se copia `largo` bytes)
  linea/col   : posición donde EMPEZÓ el token
Protege contra desbordes: si el lexema es muy largo lo trunca, y si la lista de tokens se llena deja de guardar (siempre queda lugar para el FIN). */
static void emitir(Lexer *lx, const char *tipo, const char *texto, size_t largo, int linea, int col) {
    Token *t;
    int esFin = (strcmp(tipo, "FIN") == 0);

    // Límite de tokens. Reserva siempre el último lugar para el token FIN
    if (!esFin && lx->tokens->cantidad >= MAX_TOKENS - 1) {
        if (!lx->desbordado) {
            lx->desbordado = 1;
            agregarError(lx->errores, "léxico", linea, col, "demasiados tokens (máximo %d); se ignora el resto", MAX_TOKENS - 1);
        }
        return;
    }

    // Si el lexema es muy largo, se trunca
    if (largo >= LEXEMA_MAX) {
        agregarError(lx->errores, "léxico", linea, col, "lexema demasiado largo (máximo %d caracteres); se truncó", LEXEMA_MAX - 1);
        largo = LEXEMA_MAX - 1;
    }

    // Sin problemas, se guarda el token en la lista
    t = &lx->tokens->items[lx->tokens->cantidad++];
    snprintf(t->tipo, TIPO_MAX, "%s", tipo);        // Copia el tipo a un arreglo de caracteres, asegurando que no se desborde
    memcpy(t->lexema, texto, largo);                // Copia el lexema al arreglo de caracteres, sin asumir que termina en '\0'
    t->lexema[largo] = '\0';
    t->linea = linea;
    t->columna = col;
}

// Atajo para reportar un error léxico
#define ERROR_LEX(lx, l, c, ...) agregarError((lx)->errores, "léxico", (l), (c), __VA_ARGS__)

/* ------------------------------------------------------------------ */
/* Reglas: una función por cada tipo de token                         */
/* ------------------------------------------------------------------ */

/* Comentario de bloque. Se descarta todo hasta encontrar el cierre.
Si el archivo termina antes, es un error (se reporta donde ABRIÓ el comentario) */
static void comentarioBloque(Lexer *lx) {
    int l = lx->linea, c = lx->col;
    avanzar(lx);                       // /
    avanzar(lx);                       // *
    while (!fin(lx)) {
        if (actual(lx) == '*' && siguiente(lx) == '/') {
            avanzar(lx);
            avanzar(lx);
            return;                    // Comentario cerrado
        }
        avanzar(lx);
    }
    ERROR_LEX(lx, l, c, "comentario /* sin cerrar");
}

/* Identificador o palabra reservada.  Patrón: [A-Za-z_][A-Za-z0-9_]*
Se lee la palabra completa y luego se busca en la tabla de reservadas */
static void identificador(Lexer *lx) {
    int l = lx->linea, c = lx->col;
    const char *ini = lx->s + lx->pos;  // Puntero al primer carácter
    size_t largo, i;
    const char *tipo = "ID";

    // Avanzar mientras haya letras, dígitos o guion bajo
    while (isalnum((unsigned char)actual(lx)) || actual(lx) == '_') avanzar(lx);
    // Calcular la longitud del lexema
    largo = (size_t)((lx->s + lx->pos) - ini);

    // Buscar en la tabla de palabras reservadas
    for (i = 0; RESERVADAS[i] != NULL; i++) {
        // Si el largo coincide y el contenido coincide, es una reservada
        if (strlen(RESERVADAS[i]) == largo && strncmp(RESERVADAS[i], ini, largo) == 0) {
            tipo = "RESERVADA";
            break;
        }
    }
    emitir(lx, tipo, ini, largo, l, c);
}

/* Número.  Patrones:  NUM_ENT = [0-9]+     NUM_REAL = [0-9]+[.]+[0-9]

Truco: primero se toma TODA la "palabra numérica" (dígitos, letras, guion bajo y puntos juntos) y después se valida.
Así 1.2.3, 12abc, 3., .5, 1e3 y 0x1F se reportan como un solo error "número mal formado" y no como varios tokens confusos.
Los negativos no existen aquí: -5 es el operador - y luego el 5 */
static void numero(Lexer *lx) {
    int l = lx->linea, c = lx->col;
    const char *ini = lx->s + lx->pos;
    size_t largo, i;
    int puntos = 0, digitos = 0, soloDigitosYPunto = 1;

    // Avanzar mientras haya dígitos, letras, guion bajo o puntos (lee todo lo que parece un número, aunque sea inválido)
    while (isalnum((unsigned char)actual(lx)) || actual(lx) == '_' || actual(lx) == '.')
        avanzar(lx);
    largo = (size_t)((lx->s + lx->pos) - ini);

    // Se cuentan puntos y dígitos, y se revisa que no haya otros caracteres
    for (i = 0; i < largo; i++) {
        if (ini[i] == '.') puntos++;
        else if (isdigit((unsigned char)ini[i])) digitos++;
        else soloDigitosYPunto = 0;
    }

    // Número entero: solo dígitos y ningún punto
    if (soloDigitosYPunto && puntos == 0) {
        emitir(lx, "NUM_ENT", ini, largo, l, c);
    // Número real: solo dígitos y un punto, con al menos un dígito antes y después del punto
    } else if (soloDigitosYPunto && puntos == 1 && digitos >= 2 && isdigit((unsigned char)ini[0]) && isdigit((unsigned char)ini[largo - 1])) {
        emitir(lx, "NUM_REAL", ini, largo, l, c);       // 3.14 (no .5 ni 3.)
    } else {
        ERROR_LEX(lx, l, c, "número mal formado '%.*s'", (int)largo, ini);
    }
}

/* Cadena.  Patrón: " ... " en una sola línea, con secuencias de escape (\n, \").
Un \ hace que el carácter siguiente se consuma sin interpretarlo, así \" no cierra la cadena.
Si se llega al fin de línea sin la comilla de cierre, error. */
static void cadena(Lexer *lx) {
    int l = lx->linea, c = lx->col;
    const char *ini = lx->s + lx->pos;
    avanzar(lx);                                   // comilla de apertura

    while (!finDeLinea(lx)) {
        if (actual(lx) == '\\') {                  // escape: se consumen 2 caracteres
            avanzar(lx);
            if (!finDeLinea(lx)) avanzarCaracter(lx);
        } else if (actual(lx) == '"') {            // comilla de cierre
            avanzar(lx);
            emitir(lx, "CADENA", ini, (size_t)((lx->s + lx->pos) - ini), l, c);
            return;
        } else {
            avanzarCaracter(lx);
        }
    }
    ERROR_LEX(lx, l, c, "cadena sin cerrar (falta la comilla doble de cierre)");
}

/* Carácter.  Patrón: ' un carácter o una secuencia de escape '   Ej.: 'a'  '\n'
Errores: '' (vacío), 'ab' (más de un carácter) y 'a sin cerrar */
static void caracter(Lexer *lx) {
    int l = lx->linea, c = lx->col;
    const char *ini = lx->s + lx->pos;
    int cerrado = 0;

    avanzar(lx);                                   // comilla de apertura

    // Si el primer carácter es fin de línea, es un error: ' sin cerrar
    if (finDeLinea(lx)) {
        ERROR_LEX(lx, l, c, "carácter sin cerrar");
        return;
    }

    // Si el primer carácter es una comilla simple, es un error: '' (vacío)
    if (actual(lx) == '\'') {
        avanzar(lx);
        ERROR_LEX(lx, l, c, "literal de carácter vacío ''");
        return;
    }

    // Se consume el contenido: un carácter, o un \ con el siguiente.
    if (actual(lx) == '\\') {
        avanzar(lx);
        if (!finDeLinea(lx)) avanzarCaracter(lx);
    } else {
        avanzarCaracter(lx);
    }

    // Si se llega a una comilla simple, es un cierre correcto. Se emite el token y se retorna.
    if (actual(lx) == '\'') {                      /* cierre correcto */
        avanzar(lx);
        emitir(lx, "CHAR_LIT", ini, (size_t)((lx->s + lx->pos) - ini), l, c);
        return;
    }

    // Algo salió mal. Para recuperarse se busca la comilla de cierre en la misma línea, así no se generan errores en cascada
    while (!finDeLinea(lx)) {
        if (avanzar(lx) == '\'') { cerrado = 1; break; }
    }

    if (cerrado) ERROR_LEX(lx, l, c, "literal de carácter con más de un carácter");
    else         ERROR_LEX(lx, l, c, "carácter sin cerrar (falta la comilla simple de cierre)");
}

/* Directiva #include.  Se emite como UN solo token INCLUDE con el texto completo:
     #include <stdio.h>     #include "archivo.h"
Cualquier otro # (por ejemplo #define) es un carácter no reconocido */
static void directiva(Lexer *lx) {
    int l = lx->linea, c = lx->col;
    const char *ini = lx->s + lx->pos;
    char apertura, cierre;
    const char *inicioNombre;
    int i, vacio;

    // ¿Lo que sigue es exactamente "#include"? Si no, es un # suelto
    if (strncmp(ini, "#include", 8) != 0) {
        avanzar(lx);
        ERROR_LEX(lx, l, c, "carácter no reconocido '#' (solo se admite #include)");
        return;
    }

    // Se avanza hasta el final de la directiva #include
    for (i = 0; i < 8; i++) avanzar(lx);

    // Se ignoran los espacios en blanco que puedan seguir
    while (actual(lx) == ' ' || actual(lx) == '\t') avanzar(lx);

    // Después debe venir < o "
    apertura = actual(lx);
    if (apertura != '<' && apertura != '"') {
        ERROR_LEX(lx, l, c, "directiva #include mal formada: se esperaba <archivo> o \"archivo\"");
        return;
    }
    cierre = (apertura == '<') ? '>' : '"';
    avanzar(lx);

    // Se lee el nombre hasta el cierre, sin salirse de la línea
    inicioNombre = lx->s + lx->pos;
    while (!finDeLinea(lx) && actual(lx) != cierre) avanzarCaracter(lx);

    if (finDeLinea(lx)) {
        ERROR_LEX(lx, l, c, "directiva #include mal formada: falta '%c'", cierre);
        return;
    }

    // Si el nombre está vacío, es un error
    vacio = (lx->s + lx->pos == inicioNombre);
    avanzar(lx);
    if (vacio) {
        ERROR_LEX(lx, l, c, "directiva #include mal formada: nombre de archivo vacío");
        return;
    }
    emitir(lx, "INCLUDE", ini, (size_t)((lx->s + lx->pos) - ini), l, c);
}

/* Operadores y delimitadores. Lexema más largo: primero se prueban los de 2 caracteres (<=, ++, &&...) y 
solo si ninguno coincide se prueban los de 1.
Cualquier otro símbolo (@, [, ], |, ., $...) es un carácter no reconocido */
static void operadorODelimitador(Lexer *lx) {
    int l = lx->linea, c = lx->col;
    const char *ini = lx->s + lx->pos;
    char ch = actual(lx);
    size_t i;

    // 1) Operadores de 2 caracteres.
    for (i = 0; OPERADORES_2[i] != NULL; i++) {
        // Si coincide, se consumen los 2 caracteres y se emite el token
        if (strncmp(ini, OPERADORES_2[i], 2) == 0) {
            avanzar(lx);
            avanzar(lx);
            emitir(lx, "OPERADOR", ini, 2, l, c);
            return;
        }
    }

    // 2) Operadores y delimitadores de 1 carácter.
    if (strchr(OPERADORES_1, ch) != NULL) {
        avanzar(lx);
        emitir(lx, "OPERADOR", ini, 1, l, c);
    } else if (strchr(DELIMITADORES, ch) != NULL) {     // strchr busca un carácter en una cadena
        avanzar(lx);
        emitir(lx, "DELIMITADOR", ini, 1, l, c);
    } else {
        // 3) Nada coincide: carácter no reconocido
        avanzarCaracter(lx);
        // Si es un carácter de control (ASCII < 32 o 127), se reporta como código hexadecimal
        if ((unsigned char)ch < 32 || (unsigned char)ch == 127) {
            ERROR_LEX(lx, l, c, "carácter no reconocido (código 0x%02X)", (unsigned char)ch);
        } else {
            ERROR_LEX(lx, l, c, "carácter no reconocido '%.*s'", (int)((lx->s + lx->pos) - ini), ini);
        }
    }
}

/* ------------------------------------------------------------------ */
/* Funciones públicas                                                  */
/* ------------------------------------------------------------------ */

void analizarLexico(const char *codigo, ListaTokens *tokens, ListaErrores *errores) {
    Lexer lx;
    lx.s = codigo;
    lx.pos = 0;
    lx.linea = 1;
    lx.col = 1;
    lx.tokens = tokens;
    lx.errores = errores;
    lx.desbordado = 0;
    tokens->cantidad = 0;

    // Ciclo principal: en cada vuelta se consume un token, un espacio o un comentario
    while (!fin(&lx)) {
        char c = actual(&lx);

        // Espacios en blanco: se descartan (avanzar cuenta línea y columna)
        if (c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f' || c == '\v') {
            avanzar(&lx);
            continue;
        }

        // Comentario de línea: se descarta hasta el fin de línea.
        if (c == '/' && siguiente(&lx) == '/') {
            while (!fin(&lx) && actual(&lx) != '\n') avanzar(&lx);
            continue;
        }

        // Comentario de bloque
        if (c == '/' && siguiente(&lx) == '*') {
            comentarioBloque(&lx);
            continue;
        }

        // Según el primer carácter se decide qué token empieza
        if (isalpha((unsigned char)c) || c == '_') {
            identificador(&lx);
        } else if (isdigit((unsigned char)c) || (c == '.' && isdigit((unsigned char)siguiente(&lx)))) {
            numero(&lx);                 // Atrapa .5 para reportarlo como error
        } else if (c == '"') {
            cadena(&lx);
        } else if (c == '\'') {
            caracter(&lx);
        } else if (c == '#') {
            directiva(&lx);
        } else {
            operadorODelimitador(&lx);
        }
    }

    // Marca de fin de entrada: el parser la usa para saber que ya no hay más
    emitir(&lx, "FIN", "FIN", 3, lx.linea, lx.col);
}

int leerArchivo(const char *ruta, char *buffer, size_t capacidad) {
    FILE *f = fopen(ruta, "rb");
    size_t leidos;
    int hayMas;

    if (f == NULL) return 1;

    // Se lee como máximo capacidad - 1 bytes, dejando lugar para el '\0'
    leidos = fread(buffer, 1, capacidad - 1, f);
    hayMas = (fgetc(f) != EOF);           // si queda algo, archivo demasiado grande
    fclose(f);
    if (hayMas) return 2;
    buffer[leidos] = '\0';

    // Algunos editores (Notepad) agregan el BOM de UTF-8 al inicio: se quita para que no cuente como un carácter extraño en la columna 1
    if (leidos >= 3 && memcmp(buffer, "\xEF\xBB\xBF", 3) == 0) {
        memmove(buffer, buffer + 3, leidos - 3 + 1);
    }
    return 0;
}

int escribirTokens(const ListaTokens *tokens, const char *ruta) {
    int i;
    FILE *f = fopen(ruta, "w");
    if (f == NULL) return 0;

    for (i = 0; i < tokens->cantidad; i++) {
        const Token *t = &tokens->items[i];
        if (strcmp(t->tipo, "FIN") == 0) {
            fputs("FIN\n", f);          // Última línea
        } else {
            fprintf(f, "%s|%s|%d|%d\n", t->tipo, t->lexema, t->linea, t->columna);
        }
    }
    fclose(f);
    return 1;
}
