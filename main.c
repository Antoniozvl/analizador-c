/*
main.c - Integración: léxico -> sintáctico -> semántico
Uso:   ./analizador [archivo.c]        (si no se indica, usa entrada.c)
Salidas (en directorio actual):  tokens.txt, arbol.txt, errores.txt

FLUJO
  1. Se lee el archivo de entrada.
  2. Léxico:     código  -> tokens        (tokens.txt)
  3. Sintáctico: tokens  -> árbol / AST   (arbol.txt)
  4. Semántico:  AST     -> validación y ejecución simulada
  5. Todos los errores de las tres fases se escriben juntos en errores.txt.

DECISIÓN DE INTEGRACIÓN: si una fase encuentra errores, las siguientes no se
ejecutan (con tokens incompletos o sin AST no tendrían sentido).
*/

#include <stdio.h>
#include <stdlib.h>

#include "comun/errores.h"
#include "lexico/lexer.h"
#include "sintactico/parser.h"
#include "sintactico/ast.h"
#include "semantico/semantico.h"

// static para evitar desbordamiento de la pila (stack overflow) en sistemas con poca memoria, ya que almacenan grandes estructuras
static char codigo[MAX_CODIGO];     // Almacena el código fuente leído del archivo de entrada con un máximo de MAX_CODIGO caracteres
static ListaTokens tokens;          // Almacena la lista de tokens generados por el léxico
static ListaErrores errores;        // Almacena la lista de errores encontrados en las tres fases

int main(int argc, char **argv) {
    // Se determina el archivo de entrada: si se pasa como argumento, se usa ese (ej. ./analizador pruebas/prueba1.c); sino, se usa "entrada.c" por defecto.
    const char *entrada = (argc > 1) ? argv[1] : "pruebas/entrada.c";
    int estado;         // Estado de leerArchivo: 0=ok, 1=no se pudo abrir, 2=archivo demasiado grande
    int errLex;         // Cantidad de errores léxicos
    int errSint;        // Cantidad de errores sintácticos
    int sintOk = 0;     // Indica si la fase sintáctica fue exitosa
    Nodo *ast = NULL;   // Puntero al nodo raíz del árbol sintáctico abstracto (AST)

    /* 1. Leer el archivo de entrada. */
    estado = leerArchivo(entrada, codigo, sizeof codigo);
    if (estado == 1) {
        // Texto formateado con flujo estándar de errores (stderr)
        fprintf(stderr, "No se pudo abrir el archivo: %s\n", entrada);
        return 2;
    }
    if (estado == 2) {
        fprintf(stderr, "El archivo es demasiado grande (máximo %d caracteres): %s\n", MAX_CODIGO, entrada);
        return 2;
    }

    // Se borran las salidas de ejecuciones anteriores para evitar conflictos
    remove("output/tokens.txt");
    remove("output/arbol.txt");
    remove("output/ast.dot");
    remove("output/ast.png");
    remove("output/semantico.txt");
    remove("output/errores.txt");

    // Inicializar errores (verificar si no es redundante, ya que la estructura se inicializa en cero al declararla)  !!!!
    errores.cantidad = 0;
    errores.descartados = 0;

    /* 2. Fase 1: léxico */
    analizarLexico(codigo, &tokens, &errores);  // Punteros como argumentos para modificar las estructuras directamente
    escribirTokens(&tokens, "output/tokens.txt");
    errLex = contarErrores(&errores, "léxico");
    printf("[1/3] Léxico: %d tokens, %d errores  -> tokens.txt\n", tokens.cantidad - 1, errLex);    // -1 por el token FIN

    /* 3. Fase 2: sintáctico (sólo si no hay errores léxicos) */
    if (errLex == 0) {
        ejecutarParser(&tokens, &errores, &ast, "output/arbol.txt");
        errSint = contarErrores(&errores, "sintáctico");
        sintOk = (errSint == 0);
        
        printf("[2/3] Sintáctico: %d errores  -> arbol.txt\n", errSint);

        // Exportar el AST a un archivo DOT para visualización (sólo si no hay errores sintácticos)
        if (sintOk && ast != NULL) {
            if (exportarASTDot(ast, "output/ast.dot")) {
                printf("    AST exportado correctamente -> output/ast.dot\n");

                // Convertir el archivo DOT a PNG usando Graphviz (si está instalado)
                int resultado = system("dot -Tpng output/ast.dot -o output/ast.png");

                if (resultado == 0) {
                    printf("    Imagen del AST generada -> output/ast.png\n");
                } else {
                    fprintf(stderr, "Error: no se pudo convertir el AST a PNG. Asegúrese de tener Graphviz instalado.\n");
                }
            } else {
                fprintf(stderr, "Error: no se pudo exportar el AST a output/ast.dot\n");
            }
        }
    } else {
        printf("[2/3] Sintáctico: omitido (hay errores léxicos)\n");
    }

    /* 4. Fase 3: semántico (sólo si se ejecutó el parser y no hay errores sintácticos) */
    if (sintOk) {
        ejecutarSemantico(ast, &errores, "output/semantico.txt");
        printf("[3/3] Semántico: %d errores  -> semantico.txt\n", contarErrores(&errores, "semántico"));
    } else {
        printf("[3/3] Semántico: omitido (fase anterior con errores)\n");
    }

    /* 5. Reporte final de errores */
    escribirErrores(&errores, "output/errores.txt");
    printf("Total de errores: %d  -> errores.txt\n", errores.cantidad + errores.descartados);

    liberarAST(ast);    // Libera el AST (liberarAST acepta NULL si no hubo AST)

    return (errores.cantidad == 0) ? 0 : 1;
}
