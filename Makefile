# Makefile - "make" compila todo el proyecto con gcc (C11)

CC     = gcc	# Compilador
CFLAGS = -std=c11 -Wall -Wextra -O2 -I. -Isrc -MMD -MP	# Flags de compilación (Estandar C11, warnings, warnings extra, optimizaciones, archivos .h, .h dentro de src, dependencias automáticas, generación de archivos .d)

SRC    = main.c $(wildcard src/*/*.c)	# Compila main.c y cualquier .c que haya en carpeta src o subcarpetas
OBJ    = $(SRC:.c=.o)	# Genera lista de archivos objeto (.o) a partir de los .c
TARGET = analizador		# Nombre del ejecutable final


# Crear ejecutable analizador
all: $(TARGET)	# Objeto predeterminado al ejecutar "make" (analizador)

# Compila analizador a partir de los archivos objeto ($@ analizador, $^ archivos objeto)
$(TARGET): $(OBJ)
	$(CC) $(CFLAGS) -o $@ $^

# Compila cada archivo .c a su correspondiente .o ($< archivo fuente, $@ archivo objeto)
%.o: %.c
	$(CC) $(CFLAGS) -c $< -o $@


# Comando "make run" -> ejecuta el analizador con entrada.c
run: $(TARGET)	# run depende de analizador, si no existe lo compila primero
	./$(TARGET) pruebas/entrada.c


# Comando "make pruebas" -> corre el analizador con cada archivo de pruebas/
pruebas: $(TARGET)
	@mkdir -p output
	@: > output/errores_todas.txt
	@for f in pruebas/*.c; do \
	  echo "=== $$f"; \
	  ./$(TARGET) $$f; \
	  cat output/errores.txt; \
	  { echo "=== $$f ==="; cat output/errores.txt; } >> output/errores_todos.txt; \
	done


# Elimina archivos objeto, dependencias, ejecutable y archivos de salida
clean:
	rm -f $(OBJ) $(OBJ:.o=.d) $(TARGET) $(TARGET).exe output/*.txt output/*.dot output/*.png


-include $(OBJ:.o=.d)			# Si existe, incluir dependencias automáticamente mediante .d (Al modificar un .h, se recompila el .c que lo incluya)

.PHONY: all run pruebas clean	# Indica que los objetivos no son archivos, sino comandos (evita conflictos con archivos con el mismo nombre)
