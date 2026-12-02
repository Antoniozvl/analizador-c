
#include <stdio.h>
#include <stdbool.h>

int main(void) {
    // ==========================================
    // 1. Declaraciones y tipos de datos
    // ==========================================
    int edad = 20;
    int altura, peso = 70, contador;
    float promedio = 9.5;
    char inicial = 'A';
    bool activo = true;
    bool terminado = false;

    // ==========================================
    // 2. Asignaciones y operadores
    // ==========================================
    edad = 25;
    edad += 5;
    edad -= 2;
    edad *= 2;
    edad /= 2;

    contador = 0;
    contador++;
    contador--;
    ++contador;
    --contador;

    altura = 180;
    peso = peso + 5;
    promedio = (9.5 + 8.5) / 2;

    // ==========================================
    // 3. Operadores aritméticos y precedencia
    // ==========================================
    int resultado = 10 + 5 * 2;
    int parentesis = (10 + 5) * 2;
    int modulo = 20 % 3;
    int negativo = -edad;
    int expresionCompleja = -((edad + altura) * (peso - 2)) / 3;

    // ==========================================
    // 4. Operadores relacionales y de igualdad
    // ==========================================
    bool menor = edad < altura;
    bool mayor = edad > peso;
    bool menorIgual = edad <= altura;
    bool mayorIgual = edad >= peso;
    bool igual = edad == contador;
    bool diferente = edad != contador;

    // ==========================================
    // 5. Operadores lógicos y unarios
    // ==========================================
    bool condicion1 = edad > 18 && activo;
    bool condicion2 = edad < 18 || terminado;
    bool condicion3 = !(edad == 0);
    bool condicion4 = !!activo;
    bool condicion5 = (edad > 10 && altura > 100) || !terminado;

    // ==========================================
    // 6. Estructura if
    // ==========================================
    if (edad >= 18) {
        promedio = 10.0;
    }

    // ==========================================
    // 7. Estructura if-else
    // ==========================================
    bool aprobado;

    if (promedio >= 9.0) {
        aprobado = true;
    } else {
        aprobado = false;
    }

    // ==========================================
    // 8. Estructura else-if
    // ==========================================
    if (edad < 12) {
        contador = 1;
    } else if (edad < 18) {
        contador = 2;
    } else if (edad < 60) {
        contador = 3;
    } else {
        contador = 4;
    }

    // ==========================================
    // 9. Estructuras while y bloques anidados
    // ==========================================
    int i = 0;

    while (i < 5) {
        int temporal = i * 2;

        if (temporal > 4) {
            contador++;
        } else {
            contador--;
        }

        i++;
    }

    // ==========================================
    // 10. Estructura for
    // ==========================================
    for (int j = 0; j < 10; j++) {
        resultado += j;
    }

    // For con asignación como inicialización
    for (i = 0; i < 5; i++) {
        resultado = resultado + i;
    }

    // For sin condición
    for (i = 0; ; i++) {
        if (i >= 3) {
            printf("Se alcanzó el límite de 3 iteraciones.\n");
        }
    }

    // For con secciones opcionales vacías
    for (;;) {
        contador++;
    }

    // ==========================================
    // 11. Entrada mediante scanf
    // ==========================================
    scanf("%d", &edad);
    scanf("%d %f %c", &altura, &promedio, &inicial);

    // ==========================================
    // 12. Salida mediante printf
    // ==========================================
    printf("Hola, mundo\n");
    printf("Edad: %d\n", edad);
    printf("Altura: %d, promedio: %f\n", altura, promedio);
    printf("Resultado: %d, inicial: %c\n", resultado, inicial);
    printf("Condiciones: %d %d %d\n", condicion1, condicion2, condicion3);

    // ==========================================
    // 13. Expresiones como argumentos de printf
    // ==========================================
    printf("Operacion: %d\n", (edad + altura) * 2);
    printf("Logica: %d\n", edad > 18 && activo);

    // ==========================================
    // 14. Sentencias vacías
    // ==========================================
    ;

    // ==========================================
    // 15. Return con expresión
    // ==========================================
    return (resultado + contador) * 2;
}
