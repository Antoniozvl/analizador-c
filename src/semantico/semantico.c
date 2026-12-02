/* semantico.c - Analizador semántico: validación de declaraciones, tipos, scanf y printf + interpretación simbólica. */

#include "semantico/semantico.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define T_ERR (-1)   // "tipo desconocido": ya se reportó un error en esa expresión (evita errores en cascada)

#ifdef __GNUC__
#define FORMATO(a, b) __attribute__((format(printf, a, b)))
#else
#define FORMATO(a, b)
#endif

/* ------------------------------------------------------------------ */
/* Utilidades                                                         */
/* ------------------------------------------------------------------ */

static void sin_memoria(void) {
    fprintf(stderr, "Error: sin memoria en el analizador semántico\n");
    exit(2);
}

// Cadena dinámica para armar los textos del reporte
typedef struct {
    char *texto;
    size_t largo;
    size_t capacidad;
} Cadena;

static void cadenaAgregar(Cadena *c, const char *formato, ...) FORMATO(2, 3);

static void cadenaAgregar(Cadena *c, const char *formato, ...) {
    va_list args;
    va_list copia;

    va_start(args, formato);
    va_copy(copia, args);
    int necesario = vsnprintf(NULL, 0, formato, args);
    va_end(args);

    if (necesario < 0) {
        va_end(copia);
        return;
    }

    if (c->largo + (size_t)necesario + 1 > c->capacidad) {
        size_t nueva = c->capacidad ? c->capacidad : 256;
        while (c->largo + (size_t)necesario + 1 > nueva) {
            nueva *= 2;
        }
        c->texto = realloc(c->texto, nueva);
        if (c->texto == NULL) {
            sin_memoria();
        }
        c->capacidad = nueva;
    }

    vsnprintf(c->texto + c->largo, (size_t)necesario + 1, formato, copia);
    va_end(copia);
    c->largo += (size_t)necesario;
}

/* ------------------------------------------------------------------ */
/* Contexto del análisis: tabla de símbolos con ámbitos               */
/* ------------------------------------------------------------------ */

typedef struct {
    char *nombre;
    int tipo;       // TipoDato
    int linea;      // Línea de la declaración
    int ambito;     // Número del ámbito donde se declaró (1 = bloque de main)
    int nivel;      // Profundidad de anidamiento del ámbito (1 = main)
} Simbolo;

typedef struct {
    int inicio;     // Posición en "visibles" donde empieza este ámbito
    int id;         // Número del ámbito
} Ambito;

typedef struct {
    ListaErrores *errores;

    Simbolo *simbolos;      // Todas las declaraciones, en orden (para la tabla de símbolos)
    int nsimbolos, capSimbolos;

    int *visibles;          // Pila con los símbolos visibles en este momento (índices de "simbolos")
    int nvisibles, capVisibles;

    Ambito *ambitos;        // Pila de ámbitos abiertos
    int nambitos, capAmbitos;
    int contadorAmbitos;

    Cadena es;              // Interpretación simbólica de scanf y printf (texto del reporte)
    int cantidadES;         // Cuántas llamadas a scanf/printf se interpretaron
} Ctx;

// Registra un error semántico en la posición de un nodo del AST
static void error(Ctx *ctx, const Nodo *nodo, const char *formato, ...) FORMATO(3, 4);

static void error(Ctx *ctx, const Nodo *nodo, const char *formato, ...) {
    char mensaje[MENSAJE_MAX];
    va_list args;

    va_start(args, formato);
    vsnprintf(mensaje, sizeof mensaje, formato, args);
    va_end(args);

    agregarError(ctx->errores, "semántico", nodo->linea, nodo->columna, "%s", mensaje);
}

static void abrirAmbito(Ctx *ctx) {
    if (ctx->nambitos == ctx->capAmbitos) {
        ctx->capAmbitos = ctx->capAmbitos ? ctx->capAmbitos * 2 : 16;
        ctx->ambitos = realloc(ctx->ambitos, (size_t)ctx->capAmbitos * sizeof *ctx->ambitos);
        if (ctx->ambitos == NULL) {
            sin_memoria();
        }
    }

    ctx->ambitos[ctx->nambitos].inicio = ctx->nvisibles;
    ctx->ambitos[ctx->nambitos].id = ++ctx->contadorAmbitos;
    ctx->nambitos++;
}

static void cerrarAmbito(Ctx *ctx) {
    ctx->nambitos--;
    ctx->nvisibles = ctx->ambitos[ctx->nambitos].inicio; // Las variables del ámbito dejan de ser visibles
}

// Busca una variable visible (de adentro hacia afuera). Devuelve su índice en "simbolos" o -1
static int buscar(const Ctx *ctx, const char *nombre) {
    for (int i = ctx->nvisibles - 1; i >= 0; i--) {
        if (strcmp(ctx->simbolos[ctx->visibles[i]].nombre, nombre) == 0) {
            return ctx->visibles[i];
        }
    }
    return -1;
}

// Declara una variable en el ámbito actual; error si ya existe en ese mismo ámbito
static void declarar(Ctx *ctx, const Nodo *nodo, const char *nombre, int tipo) {
    int inicio = ctx->ambitos[ctx->nambitos - 1].inicio;

    for (int i = ctx->nvisibles - 1; i >= inicio; i--) {
        const Simbolo *existente = &ctx->simbolos[ctx->visibles[i]];

        if (strcmp(existente->nombre, nombre) == 0) {
            error(ctx, nodo, "la variable '%s' ya fue declarada en este ámbito (línea %d)", nombre, existente->linea);
            return;
        }
    }

    if (ctx->nsimbolos == ctx->capSimbolos) {
        ctx->capSimbolos = ctx->capSimbolos ? ctx->capSimbolos * 2 : 32;
        ctx->simbolos = realloc(ctx->simbolos, (size_t)ctx->capSimbolos * sizeof *ctx->simbolos);
        if (ctx->simbolos == NULL) {
            sin_memoria();
        }
    }

    if (ctx->nvisibles == ctx->capVisibles) {
        ctx->capVisibles = ctx->capVisibles ? ctx->capVisibles * 2 : 32;
        ctx->visibles = realloc(ctx->visibles, (size_t)ctx->capVisibles * sizeof *ctx->visibles);
        if (ctx->visibles == NULL) {
            sin_memoria();
        }
    }

    Simbolo *s = &ctx->simbolos[ctx->nsimbolos];
    s->nombre = copiarTexto(nombre);
    s->tipo = tipo;
    s->linea = nodo->linea;
    s->ambito = ctx->ambitos[ctx->nambitos - 1].id;
    s->nivel = ctx->nambitos;

    if (s->nombre == NULL) {
        sin_memoria();
    }

    ctx->visibles[ctx->nvisibles++] = ctx->nsimbolos;
    ctx->nsimbolos++;
}

/* ------------------------------------------------------------------ */
/* Reglas de tipos                                                    */
/* ------------------------------------------------------------------ */

static const char *nombreTipo(int tipo) {
    switch (tipo) {
        case TIPO_INT:    return "int";
        case TIPO_FLOAT:  return "float";
        case TIPO_CHAR:   return "char";
        case TIPO_BOOL:   return "bool";
        case TIPO_STRING: return "cadena";
        default:          return "?";
    }
}

static int esNumerico(int tipo) {
    return tipo == TIPO_INT || tipo == TIPO_FLOAT;
}

// ¿Se puede guardar un valor de tipo "origen" en algo de tipo "destino"?
static int asignable(int destino, int origen) {
    if (destino == T_ERR || origen == T_ERR) {
        return 1; // Ya se reportó un error antes
    }
    if (destino == origen) {
        return 1;
    }
    if (SEM_PERMITIR_INT_A_FLOAT && destino == TIPO_FLOAT && origen == TIPO_INT) {
        return 1; // Única conversión implícita permitida: ampliación int -> float
    }
    return 0;
}

// ¿Sirve este tipo como condición (if, while, for, &&, ||, !)?
static int esCondicion(int tipo) {
    return tipo == TIPO_BOOL || (SEM_INT_COMO_CONDICION && tipo == TIPO_INT);
}

// ¿Es la constante 0 (para detectar divisiones entre cero)?
static int esCeroLiteral(const Nodo *nodo) {
    if (nodo->tipo != NODO_LIT) {
        return 0;
    }
    if (nodo->datos.literal.tipoDato != TIPO_INT && nodo->datos.literal.tipoDato != TIPO_FLOAT) {
        return 0;
    }
    return strtod(nodo->datos.literal.valor, NULL) == 0.0;
}

static int tipoExpr(Ctx *ctx, const Nodo *nodo);

// Tipo de una operación binaria (y revisión de que los operandos sean compatibles)
static int tipoBinario(Ctx *ctx, const Nodo *nodo) {
    const char *op = nodo->datos.binOp.operador;
    int a = tipoExpr(ctx, nodo->datos.binOp.izquierda);
    int b = tipoExpr(ctx, nodo->datos.binOp.derecha);

    if (a == T_ERR || b == T_ERR) {
        return T_ERR; // Ya se reportó el error en un operando
    }

    // + - * /
    if (strcmp(op, "+") == 0 || strcmp(op, "-") == 0 || strcmp(op, "*") == 0 || strcmp(op, "/") == 0) {
        if (!esNumerico(a) || !esNumerico(b)) {
            error(ctx, nodo, "el operador '%s' solo se aplica a int o float, pero los operandos son %s y %s", op, nombreTipo(a), nombreTipo(b));
            return T_ERR;
        }

        if (a != b && !SEM_PERMITIR_INT_A_FLOAT) {
            error(ctx, nodo, "tipos incompatibles en '%s': %s y %s (no se permiten conversiones implícitas)", op, nombreTipo(a), nombreTipo(b));
            return T_ERR;
        }

        if (strcmp(op, "/") == 0 && esCeroLiteral(nodo->datos.binOp.derecha)) {
            error(ctx, nodo, "división entre cero");
        }

        return (a == TIPO_FLOAT || b == TIPO_FLOAT) ? TIPO_FLOAT : TIPO_INT;
    }

    // %
    if (strcmp(op, "%") == 0) {
        if (a != TIPO_INT || b != TIPO_INT) {
            error(ctx, nodo, "el operador '%%' solo se aplica a int, pero los operandos son %s y %s", nombreTipo(a), nombreTipo(b));
            return T_ERR;
        }

        if (esCeroLiteral(nodo->datos.binOp.derecha)) {
            error(ctx, nodo, "módulo entre cero");
        }

        return TIPO_INT;
    }

    // < > <= >=
    if (strcmp(op, "<") == 0 || strcmp(op, ">") == 0 || strcmp(op, "<=") == 0 || strcmp(op, ">=") == 0) {
        int numericos = esNumerico(a) && esNumerico(b) && (a == b || SEM_PERMITIR_INT_A_FLOAT);

        if (!numericos && !(a == TIPO_CHAR && b == TIPO_CHAR)) {
            error(ctx, nodo, "no se puede comparar %s con %s usando '%s'", nombreTipo(a), nombreTipo(b), op);
            return T_ERR;
        }

        return TIPO_BOOL;
    }

    // == !=
    if (strcmp(op, "==") == 0 || strcmp(op, "!=") == 0) {
        int numericos = esNumerico(a) && esNumerico(b) && (a == b || SEM_PERMITIR_INT_A_FLOAT);

        if (a != b && !numericos) {
            error(ctx, nodo, "no se puede comparar %s con %s usando '%s'", nombreTipo(a), nombreTipo(b), op);
            return T_ERR;
        }

        return TIPO_BOOL;
    }

    // && ||
    if (strcmp(op, "&&") == 0 || strcmp(op, "||") == 0) {
        if (!esCondicion(a) || !esCondicion(b)) {
            error(ctx, nodo, "el operador '%s' necesita operandos %s, pero son %s y %s", op, SEM_INT_COMO_CONDICION ? "bool o int" : "bool", nombreTipo(a), nombreTipo(b));
            return T_ERR;
        }

        return TIPO_BOOL;
    }

    error(ctx, nodo, "operador desconocido '%s'", op);
    return T_ERR;
}

// Tipo de una expresión; reporta los errores que encuentre. Devuelve T_ERR si no se pudo determinar
static int tipoExpr(Ctx *ctx, const Nodo *nodo) {
    if (nodo == NULL) {
        return T_ERR;
    }

    switch (nodo->tipo) {
        case NODO_LIT:
            return nodo->datos.literal.tipoDato;

        case NODO_ID: {
            int indice = buscar(ctx, nodo->datos.identificador.nombre);

            if (indice < 0) {
                error(ctx, nodo, "la variable '%s' no ha sido declarada", nodo->datos.identificador.nombre);
                return T_ERR;
            }

            return ctx->simbolos[indice].tipo;
        }

        case NODO_UN_OP: {
            const char *op = nodo->datos.unOp.operador;
            int t = tipoExpr(ctx, nodo->datos.unOp.operando);

            if (t == T_ERR) {
                return T_ERR;
            }

            if (strcmp(op, "!") == 0) {
                if (!esCondicion(t)) {
                    error(ctx, nodo, "el operador '!' necesita un operando %s, pero es %s", SEM_INT_COMO_CONDICION ? "bool o int" : "bool", nombreTipo(t));
                    return T_ERR;
                }
                return TIPO_BOOL;
            }

            if (!esNumerico(t)) {
                error(ctx, nodo, "el operador '-' solo se aplica a int o float, pero el operando es %s", nombreTipo(t));
                return T_ERR;
            }

            return t;
        }

        case NODO_BIN_OP:
            return tipoBinario(ctx, nodo);

        default:
            return T_ERR;
    }
}

/* ------------------------------------------------------------------ */
/* Texto de expresiones y evaluación de constantes (para la           */
/* interpretación simbólica de printf)                                */
/* ------------------------------------------------------------------ */

// Escribe la expresión como texto (los subniveles van entre paréntesis para que no haya dudas)
static void exprATexto(Cadena *c, const Nodo *nodo, int anidada) {
    if (nodo == NULL) {
        return;
    }

    switch (nodo->tipo) {
        case NODO_LIT:
            cadenaAgregar(c, "%s", nodo->datos.literal.valor);
            break;

        case NODO_ID:
            cadenaAgregar(c, "%s", nodo->datos.identificador.nombre);
            break;

        case NODO_UN_OP:
            cadenaAgregar(c, "%s", nodo->datos.unOp.operador);
            exprATexto(c, nodo->datos.unOp.operando, 1);
            break;

        case NODO_BIN_OP:
            if (anidada) {
                cadenaAgregar(c, "(");
            }
            exprATexto(c, nodo->datos.binOp.izquierda, 1);
            cadenaAgregar(c, " %s ", nodo->datos.binOp.operador);
            exprATexto(c, nodo->datos.binOp.derecha, 1);
            if (anidada) {
                cadenaAgregar(c, ")");
            }
            break;

        default:
            break;
    }
}

typedef struct {
    int tipo;       // TipoDato del valor
    double valor;   // int, char, bool y float se guardan como double (suficiente para mostrarlos)
} Constante;

// Valor de un char literal: 'A' -> 65, '\n' -> 10
static int valorChar(const char *lexema) {
    if (lexema[0] == '\'' && lexema[1] == '\\') {
        switch (lexema[2]) {
            case 'n': return '\n';
            case 't': return '\t';
            case 'r': return '\r';
            case '0': return 0;
            default:  return (unsigned char)lexema[2];
        }
    }
    return (lexema[0] == '\'') ? (unsigned char)lexema[1] : (unsigned char)lexema[0];
}

// Evalúa la expresión si solo tiene literales. Devuelve 1 si es constante y 0 si no (o si no se puede evaluar)
static int evaluarConstante(const Nodo *nodo, Constante *r) {
    if (nodo == NULL) {
        return 0;
    }

    switch (nodo->tipo) {
        case NODO_LIT:
            r->tipo = nodo->datos.literal.tipoDato;
            if (r->tipo == TIPO_CHAR) {
                r->valor = valorChar(nodo->datos.literal.valor);
            } else if (r->tipo == TIPO_BOOL) {
                r->valor = strcmp(nodo->datos.literal.valor, "true") == 0 ? 1 : 0;
            } else {
                r->valor = strtod(nodo->datos.literal.valor, NULL);
            }
            return 1;

        case NODO_UN_OP: {
            Constante x;
            if (!evaluarConstante(nodo->datos.unOp.operando, &x)) {
                return 0;
            }
            if (strcmp(nodo->datos.unOp.operador, "!") == 0) {
                r->tipo = TIPO_BOOL;
                r->valor = (x.valor == 0) ? 1 : 0;
            } else {
                r->tipo = x.tipo;
                r->valor = -x.valor;
            }
            return 1;
        }

        case NODO_BIN_OP: {
            Constante x, y;
            const char *op = nodo->datos.binOp.operador;

            if (!evaluarConstante(nodo->datos.binOp.izquierda, &x) || !evaluarConstante(nodo->datos.binOp.derecha, &y)) {
                return 0;
            }

            int enteros = (x.tipo != TIPO_FLOAT && y.tipo != TIPO_FLOAT);

            if (strcmp(op, "+") == 0) { r->valor = x.valor + y.valor; }
            else if (strcmp(op, "-") == 0) { r->valor = x.valor - y.valor; }
            else if (strcmp(op, "*") == 0) { r->valor = x.valor * y.valor; }
            else if (strcmp(op, "/") == 0) {
                if (y.valor == 0) { return 0; }
                r->valor = enteros ? (double)((long long)x.valor / (long long)y.valor) : x.valor / y.valor;
            }
            else if (strcmp(op, "%") == 0) {
                if ((long long)y.valor == 0) { return 0; }
                r->valor = (double)((long long)x.valor % (long long)y.valor);
            }
            else if (strcmp(op, "<") == 0) { r->valor = x.valor < y.valor; }
            else if (strcmp(op, ">") == 0) { r->valor = x.valor > y.valor; }
            else if (strcmp(op, "<=") == 0) { r->valor = x.valor <= y.valor; }
            else if (strcmp(op, ">=") == 0) { r->valor = x.valor >= y.valor; }
            else if (strcmp(op, "==") == 0) { r->valor = x.valor == y.valor; }
            else if (strcmp(op, "!=") == 0) { r->valor = x.valor != y.valor; }
            else if (strcmp(op, "&&") == 0) { r->valor = (x.valor != 0) && (y.valor != 0); }
            else if (strcmp(op, "||") == 0) { r->valor = (x.valor != 0) || (y.valor != 0); }
            else { return 0; }

            if (strcmp(op, "+") == 0 || strcmp(op, "-") == 0 || strcmp(op, "*") == 0 || strcmp(op, "/") == 0 || strcmp(op, "%") == 0) {
                r->tipo = enteros ? TIPO_INT : TIPO_FLOAT;
            } else {
                r->tipo = TIPO_BOOL;
            }
            return 1;
        }

        default:
            return 0;
    }
}

// Escribe un valor constante según su tipo
static void constanteATexto(Cadena *c, const Constante *k) {
    switch (k->tipo) {
        case TIPO_FLOAT: cadenaAgregar(c, "%f", k->valor); break;
        case TIPO_CHAR:  cadenaAgregar(c, "%c", (int)k->valor); break;
        default:         cadenaAgregar(c, "%lld", (long long)k->valor); break;
    }
}

/* ------------------------------------------------------------------ */
/* Formatos de scanf y printf                                         */
/* ------------------------------------------------------------------ */

#define MAX_ESPECIFICADORES 32

typedef struct {
    char conversion;    // 'd' (int), 'f' (float), 'c' (char), 's' (cadena, no soportada) o '?' (desconocida)
    char texto[24];     // El especificador tal como se escribió, por ejemplo "%d" o "%.2f"
    int inicio;         // Posición en el formato (para armar la interpretación)
    int fin;
} Especificador;

// Busca los especificadores (%d, %f, %c...) del formato. Devuelve cuántos encontró
static int analizarFormato(const char *formato, Especificador *lista, int maximo) {
    int cantidad = 0;
    size_t largo = strlen(formato);

    for (size_t i = 0; i < largo; i++) {
        if (formato[i] != '%') {
            continue;
        }

        if (i + 1 < largo && formato[i + 1] == '%') {
            i++; // "%%" es un % literal
            continue;
        }

        size_t j = i + 1;

        // Banderas, ancho y precisión: %5d, %-3d, %.2f...
        while (j < largo && strchr("-+ #0123456789.", formato[j]) != NULL) {
            j++;
        }

        // Modificadores de largo: %ld, %lf, %hd
        while (j < largo && (formato[j] == 'l' || formato[j] == 'h')) {
            j++;
        }

        char conversion = '?';

        if (j < largo) {
            char c = formato[j];

            if (c == 'd' || c == 'i') conversion = 'd';
            else if (c == 'f' || c == 'F') conversion = 'f';
            else if (c == 'c') conversion = 'c';
            else if (c == 's') conversion = 's';
            j++;
        }

        if (cantidad < maximo) {
            size_t n = j - i;
            if (n >= sizeof lista[cantidad].texto) {
                n = sizeof lista[cantidad].texto - 1;
            }
            memcpy(lista[cantidad].texto, formato + i, n);
            lista[cantidad].texto[n] = '\0';
            lista[cantidad].conversion = conversion;
            lista[cantidad].inicio = (int)i;
            lista[cantidad].fin = (int)j;
            cantidad++;
        }

        i = j - 1;
    }

    return cantidad;
}

// Quita las comillas del formato (la cadena viene como "..." del léxico). Devuelve una copia que hay que liberar
static char *formatoSinComillas(const char *formato) {
    size_t largo = strlen(formato);

    if (largo >= 2 && formato[0] == '"' && formato[largo - 1] == '"') {
        char *copia = malloc(largo - 1);
        if (copia == NULL) {
            sin_memoria();
        }
        memcpy(copia, formato + 1, largo - 2);
        copia[largo - 2] = '\0';
        return copia;
    }

    return copiarTexto(formato);
}

static const char *tipoPorConversion(char conversion) {
    switch (conversion) {
        case 'd': return "int";
        case 'f': return "float";
        case 'c': return "char";
        default:  return "?";
    }
}

// Revisa que los especificadores sean soportados. Devuelve 0 si hubo algún error (ya reportado)
static int revisarEspecificadores(Ctx *ctx, const Nodo *nodo, const char *funcion, const Especificador *espec, int cantidad) {
    int ok = 1;

    for (int i = 0; i < cantidad; i++) {
        if (espec[i].conversion == 's') {
            error(ctx, nodo, "%s: el especificador '%s' no está soportado (no hay variables de cadena; use %%d, %%f o %%c)", funcion, espec[i].texto);
            ok = 0;
        } else if (espec[i].conversion == '?') {
            error(ctx, nodo, "%s: especificador de formato no válido o no soportado '%s' (use %%d, %%f o %%c)", funcion, espec[i].texto);
            ok = 0;
        }
    }

    return ok;
}

// scanf("%d %f", &a, &b)
static void validarScanf(Ctx *ctx, const Nodo *nodo) {
    char *formato = formatoSinComillas(nodo->datos.scanfNodo.formato);
    Especificador espec[MAX_ESPECIFICADORES];
    int nespec = analizarFormato(formato, espec, MAX_ESPECIFICADORES);
    const ListaNodos *vars = &nodo->datos.scanfNodo.variables;
    int especOk = revisarEspecificadores(ctx, nodo, "scanf", espec, nespec);
    int cuentaOk = ((size_t)nespec == vars->cantidad);

    if (especOk && !cuentaOk) {
        error(ctx, nodo, "scanf: el formato tiene %d especificador(es) pero se pasan %d variable(s)", nespec, (int)vars->cantidad);
    }

    ctx->cantidadES++;
    cadenaAgregar(&ctx->es, "[línea %d] scanf(%s", nodo->linea, nodo->datos.scanfNodo.formato);
    for (size_t i = 0; i < vars->cantidad; i++) {
        cadenaAgregar(&ctx->es, ", &%s", vars->items[i]->datos.identificador.nombre);
    }
    cadenaAgregar(&ctx->es, ")\n");

    for (size_t i = 0; i < vars->cantidad; i++) {
        const Nodo *var = vars->items[i];
        const char *nombre = var->datos.identificador.nombre;
        int indice = buscar(ctx, nombre);
        int tipo = T_ERR;

        if (indice < 0) {
            error(ctx, var, "la variable '%s' no ha sido declarada", nombre);
        } else {
            tipo = ctx->simbolos[indice].tipo;

            if (tipo == TIPO_BOOL) {
                error(ctx, var, "scanf no puede leer la variable '%s' porque es bool (lea un int y compárelo)", nombre);
            } else if (especOk && cuentaOk) {
                const char *esperado = tipoPorConversion(espec[i].conversion);

                if (strcmp(esperado, nombreTipo(tipo)) != 0) {
                    error(ctx, var, "scanf: el especificador '%s' espera una variable %s, pero '%s' es %s", espec[i].texto, esperado, nombre, nombreTipo(tipo));
                }
            }
        }

        if (especOk && cuentaOk) {
            cadenaAgregar(&ctx->es, "    lee un %s (%s) y lo guarda en '%s'", tipoPorConversion(espec[i].conversion), espec[i].texto, nombre);
        } else {
            cadenaAgregar(&ctx->es, "    lee un valor y lo guarda en '%s'", nombre);
        }
        if (tipo != T_ERR) {
            cadenaAgregar(&ctx->es, "  [variable %s]", nombreTipo(tipo));
        }
        cadenaAgregar(&ctx->es, "\n");
    }

    free(formato);
}

// Agrega texto literal del formato a la interpretación ("%%" se imprime como un solo "%")
static void agregarLiteral(Cadena *c, const char *texto, size_t largo) {
    for (size_t i = 0; i < largo; i++) {
        if (texto[i] == '%' && i + 1 < largo && texto[i + 1] == '%') {
            i++;
        }
        cadenaAgregar(c, "%c", texto[i]);
    }
}

// printf("... %d ...", expr1, expr2)
static void validarPrintf(Ctx *ctx, const Nodo *nodo) {
    char *formato = formatoSinComillas(nodo->datos.printfNodo.formato);
    Especificador espec[MAX_ESPECIFICADORES];
    int nespec = analizarFormato(formato, espec, MAX_ESPECIFICADORES);
    const ListaNodos *args = &nodo->datos.printfNodo.argumentos;
    int especOk = revisarEspecificadores(ctx, nodo, "printf", espec, nespec);
    int cuentaOk = ((size_t)nespec == args->cantidad);

    if (especOk && !cuentaOk) {
        error(ctx, nodo, "printf: el formato tiene %d especificador(es) pero se pasan %d argumento(s)", nespec, (int)args->cantidad);
    }

    // Tipo de cada argumento (esto también revisa que las expresiones estén bien)
    int tipos[MAX_ESPECIFICADORES];

    for (size_t i = 0; i < args->cantidad; i++) {
        int t = tipoExpr(ctx, args->items[i]);

        if (i < MAX_ESPECIFICADORES) {
            tipos[i] = t;
        }

        if (especOk && cuentaOk && i < (size_t)nespec && t != T_ERR) {
            char conversion = espec[i].conversion;
            int compatible = (conversion == 'd' && (t == TIPO_INT || t == TIPO_BOOL)) ||
                             (conversion == 'f' && t == TIPO_FLOAT) ||
                             (conversion == 'c' && t == TIPO_CHAR);

            if (!compatible) {
                error(ctx, args->items[i], "printf: el especificador '%s' espera un valor %s, pero el argumento es %s", espec[i].texto, conversion == 'd' ? "int o bool" : tipoPorConversion(conversion), nombreTipo(t));
            }
        }
    }

    // Interpretación simbólica: qué imprimiría
    ctx->cantidadES++;
    cadenaAgregar(&ctx->es, "[línea %d] printf(%s", nodo->linea, nodo->datos.printfNodo.formato);
    for (size_t i = 0; i < args->cantidad; i++) {
        cadenaAgregar(&ctx->es, ", ");
        exprATexto(&ctx->es, args->items[i], 0);
    }
    cadenaAgregar(&ctx->es, ")\n    imprime: ");

    size_t largo = strlen(formato);
    size_t pos = 0;

    for (int i = 0; i < nespec && especOk; i++) {
        agregarLiteral(&ctx->es, formato + pos, (size_t)espec[i].inicio - pos);
        pos = (size_t)espec[i].fin;

        if ((size_t)i < args->cantidad) {
            Constante k;

            if (evaluarConstante(args->items[i], &k)) {
                constanteATexto(&ctx->es, &k);
            } else {
                cadenaAgregar(&ctx->es, "<");
                exprATexto(&ctx->es, args->items[i], 0);
                if (i < MAX_ESPECIFICADORES && tipos[i] != T_ERR) {
                    cadenaAgregar(&ctx->es, ": %s", nombreTipo(tipos[i]));
                }
                cadenaAgregar(&ctx->es, ">");
            }
        } else {
            cadenaAgregar(&ctx->es, "<falta argumento>");
        }
    }

    if (especOk) {
        agregarLiteral(&ctx->es, formato + pos, largo - pos);
    } else {
        agregarLiteral(&ctx->es, formato, largo);
    }
    cadenaAgregar(&ctx->es, "\n");

    free(formato);
}

/* ------------------------------------------------------------------ */
/* Recorrido de las sentencias                                        */
/* ------------------------------------------------------------------ */

static void validarSent(Ctx *ctx, const Nodo *nodo);

// Revisa una condición (if, while, for)
static void validarCondicion(Ctx *ctx, const Nodo *condicion, const char *donde) {
    int t = tipoExpr(ctx, condicion);

    if (t != T_ERR && !esCondicion(t)) {
        error(ctx, condicion, "la condición del %s debe ser %s, pero es %s", donde, SEM_INT_COMO_CONDICION ? "bool o int" : "bool", nombreTipo(t));
    }
}

static void validarSent(Ctx *ctx, const Nodo *nodo) {
    if (nodo == NULL) {
        return;
    }

    switch (nodo->tipo) {
        case NODO_BLOQUE:
            abrirAmbito(ctx);
            for (size_t i = 0; i < nodo->datos.bloque.sentencias.cantidad; i++) {
                validarSent(ctx, nodo->datos.bloque.sentencias.items[i]);
            }
            cerrarAmbito(ctx);
            break;

        case NODO_DECL:
            for (size_t i = 0; i < nodo->datos.declaracion.variables.cantidad; i++) {
                const Nodo *var = nodo->datos.declaracion.variables.items[i];
                int destino = nodo->datos.declaracion.tipoDato;

                // Primero se revisa el inicializador y después se declara: int x = x + 1; usa un x que aún no existe
                if (var->datos.variable.inicializador != NULL) {
                    int t = tipoExpr(ctx, var->datos.variable.inicializador);

                    if (!asignable(destino, t)) {
                        error(ctx, var, "no se puede inicializar '%s' (%s) con un valor %s", var->datos.variable.nombre, nombreTipo(destino), nombreTipo(t));
                    }
                }

                declarar(ctx, var, var->datos.variable.nombre, destino);
            }
            break;

        case NODO_ASIG: {
            const char *nombre = nodo->datos.asignacion.nombre;
            const char *op = nodo->datos.asignacion.operador;
            int indice = buscar(ctx, nombre);
            int t = tipoExpr(ctx, nodo->datos.asignacion.expresion); // También revisa la expresión si la variable no existe

            if (indice < 0) {
                error(ctx, nodo, "la variable '%s' no ha sido declarada", nombre);
                break;
            }

            int destino = ctx->simbolos[indice].tipo;

            if (t == T_ERR) {
                break;
            }

            if (strcmp(op, "=") == 0) {
                if (!asignable(destino, t)) {
                    error(ctx, nodo, "no se puede asignar un valor %s a '%s' (%s)", nombreTipo(t), nombre, nombreTipo(destino));
                }
            } else {
                // += -= *= /= : solo con números
                if (!esNumerico(destino) || !esNumerico(t)) {
                    error(ctx, nodo, "el operador '%s' solo se aplica a int o float, pero '%s' es %s y el valor es %s", op, nombre, nombreTipo(destino), nombreTipo(t));
                } else if (!asignable(destino, t)) {
                    error(ctx, nodo, "no se puede aplicar '%s' a '%s' (%s) con un valor %s", op, nombre, nombreTipo(destino), nombreTipo(t));
                } else if (strcmp(op, "/=") == 0 && esCeroLiteral(nodo->datos.asignacion.expresion)) {
                    error(ctx, nodo, "división entre cero");
                }
            }
            break;
        }

        case NODO_INC_DEC: {
            const char *nombre = nodo->datos.incDec.nombre;
            int indice = buscar(ctx, nombre);

            if (indice < 0) {
                error(ctx, nodo, "la variable '%s' no ha sido declarada", nombre);
            } else if (!esNumerico(ctx->simbolos[indice].tipo)) {
                error(ctx, nodo, "el operador '%s' solo se aplica a int o float, pero '%s' es %s", nodo->datos.incDec.operador, nombre, nombreTipo(ctx->simbolos[indice].tipo));
            }
            break;
        }

        case NODO_IF:
            validarCondicion(ctx, nodo->datos.condicional.condicion, "if");
            validarSent(ctx, nodo->datos.condicional.bloqueIf);
            validarSent(ctx, nodo->datos.condicional.bloqueElse); // Bloque u otro if (else if); NULL si no hay else
            break;

        case NODO_WHILE:
            validarCondicion(ctx, nodo->datos.cicloWhile.condicion, "while");
            validarSent(ctx, nodo->datos.cicloWhile.bloque);
            break;

        case NODO_FOR:
            // Las variables declaradas en la inicialización del for solo existen dentro del for
            abrirAmbito(ctx);
            validarSent(ctx, nodo->datos.cicloFor.inicializacion);
            if (nodo->datos.cicloFor.condicion != NULL) {
                validarCondicion(ctx, nodo->datos.cicloFor.condicion, "for");
            }
            validarSent(ctx, nodo->datos.cicloFor.paso);
            validarSent(ctx, nodo->datos.cicloFor.bloque);
            cerrarAmbito(ctx);
            break;

        case NODO_SCANF:
            validarScanf(ctx, nodo);
            break;

        case NODO_PRINTF:
            validarPrintf(ctx, nodo);
            break;

        case NODO_RETURN: {
            int t = tipoExpr(ctx, nodo->datos.retorno.expresion);

            if (t != T_ERR && t != TIPO_INT) {
                error(ctx, nodo, "main devuelve int, pero el return devuelve %s", nombreTipo(t));
            }
            break;
        }

        default:
            break;
    }
}

/* ------------------------------------------------------------------ */
/* Función principal y reporte                                        */
/* ------------------------------------------------------------------ */

void ejecutarSemantico(const Nodo *ast, ListaErrores *errores, const char *ruta) {
    Ctx ctx;
    memset(&ctx, 0, sizeof ctx);
    ctx.errores = errores;

    if (ast == NULL) {
        return; // No hay AST que analizar
    }

    int erroresAntes = contarErrores(errores, "semántico");

    // Recorrido: valida todo y va armando la tabla de símbolos y la interpretación de E/S
    if (ast->tipo == NODO_PROGRAMA) {
        validarSent(&ctx, ast->datos.programa.bloque);
    }

    int erroresSem = contarErrores(errores, "semántico") - erroresAntes;

    // Reporte: tabla de símbolos + interpretación simbólica de scanf y printf
    FILE *f = fopen(ruta, "w");

    if (f != NULL) {
        fprintf(f, "ANÁLISIS SEMÁNTICO\n");
        fprintf(f, "==================\n\n");
        fprintf(f, "Resultado: %d error(es) semántico(s)%s\n", erroresSem, erroresSem == 0 ? " -> el programa es semánticamente correcto" : " (ver errores.txt)");
        fprintf(f, "Tipos: int -> float %s; no hay otras conversiones implícitas. Condiciones: %s.\n\n",
                SEM_PERMITIR_INT_A_FLOAT ? "permitido" : "NO permitido", SEM_INT_COMO_CONDICION ? "bool o int" : "solo bool");

        fprintf(f, "1. TABLA DE SÍMBOLOS (%d variable(s) declarada(s))\n", ctx.nsimbolos);
        fprintf(f, "------------------------------------------------\n");

        if (ctx.nsimbolos == 0) {
            fprintf(f, "(no se declararon variables)\n");
        } else {
            fprintf(f, "%-18s %-7s %-8s %-6s %s\n", "Variable", "Tipo", "Ámbito", "Nivel", "Declarada en la línea");

            for (int i = 0; i < ctx.nsimbolos; i++) {
                const Simbolo *s = &ctx.simbolos[i];
                fprintf(f, "%-18s %-7s %-8d %-6d %d\n", s->nombre, nombreTipo(s->tipo), s->ambito, s->nivel, s->linea);
            }
        }

        fprintf(f, "\n(Ámbito 1 = bloque de main; cada bloque { } y cada for abren un ámbito nuevo.)\n\n");

        fprintf(f, "2. INTERPRETACIÓN SIMBÓLICA DE scanf Y printf (%d llamada(s))\n", ctx.cantidadES);
        fprintf(f, "--------------------------------------------------------\n");

        if (ctx.cantidadES == 0) {
            fprintf(f, "(el programa no usa scanf ni printf)\n");
        } else {
            fprintf(f, "%s", ctx.es.texto != NULL ? ctx.es.texto : "");
            fprintf(f, "\n<expr: tipo> = valor que se calcula al ejecutar; si la expresión solo tiene constantes se muestra su valor.\n");
        }

        fclose(f);
    }

    // Liberar memoria
    for (int i = 0; i < ctx.nsimbolos; i++) {
        free(ctx.simbolos[i].nombre);
    }
    free(ctx.simbolos);
    free(ctx.visibles);
    free(ctx.ambitos);
    free(ctx.es.texto);
}
