#ifndef WORKER_H
#define WORKER_H

#include <sys/types.h>
#include <sys/stat.h>

#define MAX_PATH 512
#define MAX_FILES 1000

// Estructura para almacenar metadatos de archivos en memoria
typedef struct {
    char ruta[MAX_PATH];
    ino_t inode;
    off_t tamano;
    mode_t permisos;
    time_t mtime;
} ArchivoMetadata;

// Estructura para estadísticas en Memoria Compartida (Requerida por rúbrica)
struct stats {
    long archivos_copiados;
    long bytes_copiados;
    long errores;
};

// Funciones comunes
int copiarArchivo(const char *origen, const char *destino);

#endif // WORKER_H
