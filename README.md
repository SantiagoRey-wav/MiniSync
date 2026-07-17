# Mini Sistema de Sincronización de Archivos (MiniSync)

Este proyecto implementa una versión simplificada de un servicio de sincronización de archivos (estilo rsync) en lenguaje C bajo Linux.

## Características Implementadas
* **Logger Independiente**: Proceso que recibe registros mediante tuberías con nombre (FIFO).
* **Escáner de Directorios**: Recorrido recursivo y captura de metadatos de archivos (i-nodos, timestamps).
* **Multiproceso**: Arquitectura sincronizada mediante Monitor (Padre) y 2 Workers (Hijos) creados vía `fork()`.
* **Comunicación Interna**: Envío de tareas vía Pipes ordinarios, estadísticas compartidas por memoria compartida de POSIX protegida por semáforos.
* **Sincronización Incremental**: Detección inteligente de archivos nuevos o modificados antes de proceder a la copia.
* **Demonio (Daemon)**: Ejecución del monitor en segundo plano.

## Instrucciones de Compilación y Uso

### 1. Compilar todo el sistema:
```bash
make
