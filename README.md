# Analizador léxico, sintáctico y semántico para un subconjunto de C

Compilador front-end escrito en C, sin Lex/Flex ni Yacc/Bison. Lee un programa en un subconjunto del lenguaje C y lo analiza en tres fases: genera los tokens, valida la estructura con una gramática libre de contexto LL(1) y revisa el significado (variables, tipos, `scanf` y `printf`). También produce el árbol de derivación, el AST (como imagen con Graphviz) y una interpretación simbólica de las llamadas de entrada y salida.

## Características

- **Léxico:** tabla de tokens con tipo, lexema, línea y columna; lexema más largo; comentarios `//` y `/* */`; detección de errores léxicos sin detenerse en el primero.
- **Sintáctico:** parser descendente recursivo predictivo (una función por no terminal) que construye el árbol de derivación y el AST. Mensajes del tipo `se esperaba ';' pero se encontró 'x'`.
- **Semántico:** tabla de símbolos con ámbitos, comprobación de tipos, validación de formatos de `scanf`/`printf` e interpretación simbólica de ambos.
- **Salidas legibles:** `tokens.txt`, `arbol.txt`, `ast.dot`/`ast.png`, `semantico.txt` y `errores.txt`.
- Sin memoria dinámica en el léxico ni en la lista de errores; el AST se libera completo al terminar.

## Estructura del proyecto

```
analizador-c
├── main.c                  # Integra las tres fases
├── Makefile
├── output/                 # Archivos de salida
├── pruebas/
│   └── entrada.c           # Programa de entrada por defecto
└── src
    ├── comun
    │   ├── errores.c       # Lista de errores compartida por las tres fases
    │   └── errores.h
    ├── lexico
    │   ├── lexer.c
    │   └── lexer.h
    ├── sintactico
    │   ├── parser.c        # Parser descendente recursivo
    │   ├── parser.h
    │   ├── ast.c           # Nodos, listas, liberación y exportación a .dot
    │   └── ast.h
    └── semantico
        ├── semantico.c
        └── semantico.h
```

## Requisitos

- Compilador de C (GCC o Clang) y `make`.
- [Graphviz](https://graphviz.org/) (opcional): solo para generar `output/ast.png`. Sin él, el análisis funciona igual y se muestra un aviso.

## Compilación y uso

```bash
git clone <url-del-repositorio>
cd analizador-c
mkdir -p output
make
./analizador                       # analiza pruebas/entrada.c
./analizador pruebas/otro.c        # analiza otro archivo
```

### Flujo

```
entrada.c → LÉXICO → tokens → SINTÁCTICO → AST → SEMÁNTICO → errores y reporte
```

Si una fase encuentra errores, las siguientes no se ejecutan (con tokens incompletos o sin AST no tendrían sentido). Los errores de las tres fases se escriben juntos en `errores.txt`.

### Salida en pantalla

```
[1/3] Léxico: 82 tokens, 0 errores  -> tokens.txt
[2/3] Sintáctico: 0 errores  -> arbol.txt
    AST exportado correctamente -> output/ast.dot
    Imagen del AST generada -> output/ast.png
[3/3] Semántico: 0 errores  -> semantico.txt
Total de errores: 0  -> errores.txt
```

El programa devuelve `0` si no hubo errores de análisis, `1` si los hubo y `2` si no pudo leer el archivo de entrada.

### Archivos generados en `output/`

| Archivo | Contenido |
|---|---|
| `tokens.txt` | Un token por línea: `TIPO\|lexema\|línea\|columna`, y una línea final `FIN` |
| `arbol.txt` | Árbol de derivación con sangría por nivel (solo si no hay errores sintácticos) |
| `ast.dot` / `ast.png` | AST en formato Graphviz y su imagen (solo si no hay errores sintácticos) |
| `semantico.txt` | Tabla de símbolos e interpretación simbólica de cada `scanf` y `printf` |
| `errores.txt` | Errores de las tres fases: `[fase] Línea L, col C: mensaje` |

Cada ejecución borra las salidas anteriores.

## El lenguaje que acepta

**Acepta:** `#include <...>` / `#include "..."`, `int main()` o `int main(void)`, declaraciones (`int`, `float`, `char`, `bool`) con o sin valor inicial, asignaciones simples y compuestas (`=`, `+=`, `-=`, `*=`, `/=`), `x++`, `x--`, `++x`, `--x` como sentencia, `if` / `else if` / `else`, `while`, `for`, `scanf`, `printf`, expresiones aritméticas, relacionales y lógicas con paréntesis y operadores unarios, bloques anidados, `return` con expresión y la sentencia vacía `;`.

**No acepta (por diseño):** `if`, `while` o `for` sin llaves; `++`/`--` dentro de expresiones (`x = i++ + 1;`); arreglos, punteros, funciones propias, `do-while`, `switch`, operador ternario; llamadas distintas de `scanf` y `printf`; cadenas como expresión; `#define`; `return` sin valor.

### Ejemplo

```c
#include <stdio.h>

int main(void) {
    int n, suma = 0;
    scanf("%d", &n);
    for (int i = 1; i <= n; i++) {
        suma += i;
    }
    printf("Suma: %d\n", suma);
    return 0;
}
```

Interpretación simbólica en `semantico.txt` (formato real de la salida):

```
[línea 4] scanf("%d", &n)
lee un int (%d) y lo guarda en 'n' [variable int]
[línea 8] printf("Suma: %d\n", suma)
imprime: Suma: <suma: int>\n
```

### Ejemplo de errores

```
[léxico] Línea 2, col 15: número mal formado '1.2.3'
[sintáctico] Línea 3, col 14: se esperaba ';', después de '5', pero la línea 4 empieza con 'x'
[semántico] Línea 9, col 5: la variable 'y' no ha sido declarada
```

## Fase 1: Analizador léxico

Convierte el texto en tokens. Siempre toma el lexema más largo posible (`<=` y no `<` seguido de `=`), distingue palabras reservadas de identificadores y descarta espacios y comentarios sin perder la cuenta de línea y columna.

| Tipo | Qué es | Ejemplos |
|---|---|---|
| `RESERVADA` | 15 palabras reservadas | `int float char bool void if else while for return main scanf printf true false` |
| `ID` | Nombre de variable | `x`, `suma_1`, `_tmp` |
| `NUM_ENT` | Entero | `0`, `42` |
| `NUM_REAL` | Real (sin exponente) | `3.14` |
| `CHAR_LIT` | Carácter | `'a'`, `'\n'` |
| `CADENA` | Cadena en una línea | `"hola %d\n"` |
| `INCLUDE` | Directiva completa, un solo token | `#include <stdio.h>` |
| `OPERADOR` | Operadores | `= += -= *= /= ++ -- + - * / % < > <= >= == != && \|\| ! &` |
| `DELIMITADOR` | Separadores | `, ; ( ) { }` |
| `FIN` | Fin de la entrada | siempre el último token |

Patrones: `ID = [A-Za-z_][A-Za-z0-9_]*`, `NUM_ENT = [0-9]+`, `NUM_REAL = [0-9]+[.][0-9]+`. Los negativos no existen como token: `-5` es el operador `-` y luego `5`.

Errores léxicos que reporta (y continúa después de cada uno): carácter no reconocido, cadena o carácter sin cerrar, literal de carácter vacío o de más de un símbolo, número mal formado (`1.2.3`, `12abc`, `3.`, `.5`, `1e3`, `0x1F`), comentario `/*` sin cerrar y `#include` mal formado.

Límites: 20 000 tokens por programa, 512 caracteres por lexema, 1 MB de entrada y 1 000 errores guardados.

## Fase 2: Analizador sintáctico

Parser **descendente recursivo**: hay una función por cada no terminal de la gramática y cada una decide qué producción aplicar mirando solo el token actual. Es la traducción directa de una gramática LL(1).

- Construye el **árbol de derivación** (`arbol.txt`) y el **AST** (`ast.dot`/`ast.png`). El AST es más compacto: no guarda los no terminales intermedios, solo los nodos que importan para el significado.
- La **asociatividad izquierda** se resuelve al construir el AST: cada cola de expresión (`AddR`, `MulR`, ...) es un ciclo que acumula el resultado hacia la izquierda, así `10 - 3 - 2` es `(10 - 3) - 2`.
- Solo se reporta el **primer error** sintáctico: sin recuperación, todo lo que viniera después sería consecuencia suya.
- Si el token que estorba está en una línea posterior, el error se reporta justo después del token anterior (donde falta el `;` o el `)`), no en la línea siguiente.
- Si el análisis falla, `arbol.txt` se elimina: un árbol incompleto no es un árbol de derivación válido.

## Fase 3: Analizador semántico

Recorre el AST sin modificarlo.

- **Ámbitos:** cada bloque `{ }` y cada `for` abre un ámbito. Una variable interna puede ocultar a una externa con el mismo nombre; declarar dos veces en el mismo ámbito es un error. Una variable declarada en el `for` solo existe dentro de él.
- **Tipos:** `+ - * /` sobre `int`/`float`; `%` solo con `int`; relacionales sobre números o `char` con `char`; `==`/`!=` sobre el mismo tipo; `&&`, `||`, `!` sobre `bool` o `int`. Un `char` o un `bool` no se mezclan con números.
- **Otras revisiones:** variable usada sin declarar, tipo incompatible en declaración o asignación, condición de tipo incorrecto, `++`/`--` sobre tipos que no los admiten, división o módulo entre la constante cero, `return` de un tipo distinto de `int`.
- **`scanf` / `printf`:** se analiza el formato y se compara con los argumentos (cantidad y tipo). Se aceptan `%d`, `%f`, `%c`, banderas, ancho, precisión y largo (`%5d`, `%.2f`, `%ld`) y `%%`; `%s`, `%x`, `%u`, `%e` y otros no están soportados. Una variable `bool` no se puede leer con `scanf`.
- **Interpretación simbólica:** describe lo que haría cada llamada sin ejecutar el programa. Si los argumentos de un `printf` son constantes, calcula el valor; si no, muestra la expresión y su tipo entre `< >`.

Las conversiones implícitas se controlan con dos opciones en `src/semantico/semantico.h` (cambiar `1` por `0` y recompilar):

| Opción | Valor actual | Qué controla |
|---|---|---|
| `SEM_PERMITIR_INT_A_FLOAT` | `1` | Un `int` puede usarse donde se espera un `float`. Con `0`, `int` y `float` nunca se mezclan |
| `SEM_INT_COMO_CONDICION` | `1` | `if`, `while`, `for`, `&&`, `||` y `!` aceptan un `int` (distinto de 0 es verdadero). Con `0`, solo `bool` |

## Fundamento teórico

### Gramática libre de contexto

G = (V, Σ, P, S) con S = `Programa`: 42 no terminales, 49 terminales y 96 producciones. La gramática es **LL(1)** y se verificó, calculando FIRST, FOLLOW y la tabla predictiva, que no tiene conflictos. Los terminales entre comillas simples son literales y ε es la cadena vacía.

```
Programa     → ListaInc 'int' 'main' '(' ParamOpt ')' Bloque
ParamOpt     → 'void' | ε
ListaInc     → INCLUDE ListaInc | ε
Bloque       → '{' ListaSent '}'
ListaSent    → Sent ListaSent | ε
Sent         → Decl ';' | Asignacion ';' | IfSent | WhileSent | ForSent
             | Bloque | ScanfSent ';' | PrintfSent ';' | 'return' Expr ';' | ';'

Decl         → Tipo DeclItem ListaDeclR
Tipo         → 'int' | 'float' | 'char' | 'bool'
ListaDeclR   → ',' DeclItem ListaDeclR | ε
DeclItem     → ID InitOpt
InitOpt      → '=' Expr | ε
Asignacion   → ID AsigResto | '++' ID | '--' ID
AsigResto    → OpAsig Expr | '++' | '--'
OpAsig       → '=' | '+=' | '-=' | '*=' | '/='

IfSent       → 'if' '(' Expr ')' Bloque ElseOpt
ElseOpt      → 'else' ElseCuerpo | ε
ElseCuerpo   → Bloque | IfSent
WhileSent    → 'while' '(' Expr ')' Bloque
ForSent      → 'for' '(' ForInit ';' ExprOpt ';' ForPaso ')' Bloque
ForInit      → Decl | Asignacion | ε
ForPaso      → Asignacion | ε
ExprOpt      → Expr | ε

ScanfSent    → 'scanf' '(' CADENA ',' ListaDir ')'
ListaDir     → '&' ID ListaDirR
ListaDirR    → ',' '&' ID ListaDirR | ε
PrintfSent   → 'printf' '(' CADENA PrintfArgs ')'
PrintfArgs   → ',' Expr PrintfArgs | ε

Expr   → OrE
OrE    → AndE OrR      OrR   → '||' AndE OrR | ε
AndE   → EqE AndR      AndR  → '&&' EqE AndR | ε
EqE    → RelE EqR      EqR   → ('==' | '!=') RelE EqR | ε
RelE   → AddE RelR     RelR  → ('<' | '>' | '<=' | '>=') AddE RelR | ε
AddE   → MulE AddR     AddR  → ('+' | '-') MulE AddR | ε
MulE   → UnE MulR      MulR  → ('*' | '/' | '%') UnE MulR | ε
UnE    → ('!' | '-') UnE | Prim
Prim   → ID | NUM_ENT | NUM_REAL | CHAR_LIT | 'true' | 'false' | '(' Expr ')'
```

### Prioridad y asociatividad

Cada nivel de prioridad tiene su propio no terminal; cuanto más abajo está un operador en la cadena de derivación, más fuerte se pega a sus operandos.

| Nivel | Operadores | No terminales | Asociatividad |
|---|---|---|---|
| 1 (menor) | `\|\|` | `OrE`, `OrR` | izquierda |
| 2 | `&&` | `AndE`, `AndR` | izquierda |
| 3 | `==` `!=` | `EqE`, `EqR` | izquierda |
| 4 | `<` `>` `<=` `>=` | `RelE`, `RelR` | izquierda |
| 5 | `+` `-` | `AddE`, `AddR` | izquierda |
| 6 | `*` `/` `%` | `MulE`, `MulR` | izquierda |
| 7 | `!` `-` (unarios) | `UnE` | derecha |
| 8 (mayor) | `( )`, identificadores, literales | `Prim` | no aplica |

La asignación y `++`/`--` son sentencias, no operadores de expresión.

### Por qué la gramática no es ambigua

1. **Un nivel por prioridad.** La gramática ingenua `E → E + E | E * E | ( E ) | id` da dos árboles para `a + b * c`. Separar un no terminal por nivel deja un único árbol: `a + (b * c)`.
2. **Recursión izquierda eliminada.** `A → A α | β` se transforma en `A → β A'`, `A' → α A' | ε`. Esto evita el ciclo infinito de un parser descendente, pero inclina el árbol a la derecha, y por eso la asociatividad izquierda se corrige en el AST.
3. **Cuerpos siempre con llaves.** Elimina el *else colgante*: un `else` solo puede pertenecer al `if` cuyo bloque acaba de cerrarse.
4. **LL(1).** Con un solo token de anticipación hay a lo sumo una producción aplicable en cada paso, por lo que la derivación más a la izquierda de cada cadena es única.

### Lema del bombeo y autómata de pila

El lenguaje de los paréntesis balanceados L = { (ⁿ )ⁿ | n ≥ 0 } **no es regular**. Por el lema del bombeo, para una longitud de bombeo p la cadena w = (ᵖ )ᵖ se descompone como w = xyz con y formada solo por `(` y |y| ≥ 1; al bombear con i = 2 resultan más `(` que `)` y la cadena sale de L. Como los bloques `{ }` y los paréntesis anidados de C tienen esa misma forma, un autómata finito no basta: hace falta una **pila**.

El reconocedor es un **autómata de pila determinista** M = (Q, Σ′, Γ, δ, q₀, Z₀, F) que acepta por estado final:

| Componente | Definición |
|---|---|
| Q | {q₀, q_f} ∪ { q_a : a ∈ Σ′ }: 52 estados; q_a significa «el token de anticipación es a» |
| Σ′ | Σ ∪ {FIN}: los 49 terminales más el fin de entrada |
| Γ | V ∪ Σ ∪ {Z₀}: no terminales, terminales y fondo de la pila |
| q₀, Z₀, F | estado inicial, fondo de pila y F = {q_f} |

| Regla | Transición | Significado |
|---|---|---|
| 1. Inicio | δ(q₀, a, Z₀) = (q_a, Programa Z₀) | Lee el primer token y apila el símbolo inicial |
| 2. Expansión | δ(q_a, ε, A) = (q_a, α) si M[A, a] contiene A → α | Reemplaza el no terminal por su producción, sin consumir entrada |
| 3. Emparejamiento | δ(q_a, b, a) = (q_b, ε) | El tope es el terminal a y coincide: lo desapila y lee el siguiente token |
| 4. Aceptación | δ(q_FIN, ε, Z₀) = (q_f, Z₀) | La entrada terminó y en la pila solo queda Z₀ |

Al expandir `Bloque → '{' ListaSent '}'`, el `}` queda apilado debajo del contenido: cada `{` anidado apila otro `}`, y la altura de la pila crece con la profundidad de anidamiento. El parser descendente recursivo es el modelo en software de este autómata: la pila de llamadas hace el papel de la pila, y mirar un token equivale a guardar la anticipación en el estado.