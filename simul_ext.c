#include <stdio.h>
#include <string.h>
#include <ctype.h>
#include "cabeceras.h"

#define LONGITUD_COMANDO 100

int ParticionValida(EXT_SIMPLE_SUPERBLOCK *sb, EXT_BYTE_MAPS *mapas,
                    EXT_ENTRADA_DIR directorio[], EXT_SIMPLE_INODE inodos[]);
void ContarLibres(EXT_SIMPLE_SUPERBLOCK *sb, EXT_BYTE_MAPS *mapas);
int ComprobarComando(char comando[], char orden[], char nombre[], char destino[]);
int BuscaFich(EXT_ENTRADA_DIR directorio[], char nombre[]);
void LeeSuperBloque(EXT_SIMPLE_SUPERBLOCK *sb);
void Printbytemaps(EXT_BYTE_MAPS *mapas);
void Directorio(EXT_ENTRADA_DIR directorio[], EXT_SIMPLE_INODE inodos[]);
unsigned int NumeroBloques(unsigned int bytes);
void Imprimir(EXT_SIMPLE_INODE *inodo, EXT_DATOS disco[]);
void Borrar(EXT_ENTRADA_DIR *entrada, EXT_SIMPLE_INODE inodos[],
            EXT_BYTE_MAPS *mapas, EXT_SIMPLE_SUPERBLOCK *sb);
int Copiar(EXT_ENTRADA_DIR directorio[], EXT_SIMPLE_INODE inodos[],
           EXT_BYTE_MAPS *mapas, EXT_SIMPLE_SUPERBLOCK *sb,
           EXT_DATOS disco[], int origen, char nombre[]);
int GrabarDatos(FILE *fich, EXT_DATOS disco[], EXT_SIMPLE_INODE *inodo);
int GrabarMetadatos(FILE *fich, EXT_DATOS disco[]);

int main(void)
{
    EXT_DATOS disco[MAX_BLOQUES_PARTICION];
    EXT_SIMPLE_SUPERBLOCK sb;
    EXT_BYTE_MAPS mapas;
    EXT_BLQ_INODOS tabla;
    EXT_ENTRADA_DIR directorio[MAX_FICHEROS];
    char comando[LONGITUD_COMANDO], orden[LONGITUD_COMANDO];
    char nombre[LONGITUD_COMANDO], destino[LONGITUD_COMANDO];

    FILE *fent = fopen("particion.bin", "r+b");
    if (fent == NULL) {
        perror("particion.bin");
        return 1;
    }

    size_t leidos = fread(disco, SIZE_BLOQUE, MAX_BLOQUES_PARTICION, fent);
    if (leidos != MAX_BLOQUES_PARTICION) {
        fprintf(stderr, "ERROR: Lectura incompleta de particion.bin (%zu bloques)\n", leidos);
        fclose(fent);
        return 1;
    }

    memcpy(&sb, disco[0].dato, sizeof sb);
    memcpy(&mapas, disco[1].dato, sizeof mapas);
    memcpy(&tabla, disco[2].dato, sizeof tabla);
    memcpy(directorio, disco[3].dato, sizeof directorio);

    if (!ParticionValida(&sb, &mapas, directorio, tabla.blq_inodos)) {
        fprintf(stderr, "ERROR: Partición no válida\n");
        fclose(fent);
        return 1;
    }

    ContarLibres(&sb, &mapas);

    for (;;) {
        printf(">> ");
        fflush(stdout);
        if (fgets(comando, sizeof comando, stdin) == NULL)
            break;

        if (strchr(comando, '\n') == NULL) {
            int c = getchar();
            if (c != '\n' && c != EOF) {
                while (c != '\n' && c != EOF)
                    c = getchar();
                puts("ERROR: Comando demasiado largo");
                continue;
            }
        }
        if (!ComprobarComando(comando, orden, nombre, destino))
            continue;

        if (strcmp(orden, "salir") == 0)
            break;
        if (strcmp(orden, "info") == 0) {
            LeeSuperBloque(&sb);
            continue;
        }
        if (strcmp(orden, "bytemaps") == 0) {
            Printbytemaps(&mapas);
            continue;
        }
        if (strcmp(orden, "dir") == 0) {
            Directorio(directorio, tabla.blq_inodos);
            continue;
        }

        int entrada = BuscaFich(directorio, nombre);
        if (entrada == -1) {
            printf("ERROR: Fichero %s no encontrado\n", nombre);
            continue;
        }

        int n = directorio[entrada].dir_inodo;
        if (strcmp(orden, "imprimir") == 0) {
            Imprimir(&tabla.blq_inodos[n], disco);
            continue;
        }

        if (strcmp(orden, "remove") == 0) {
            Borrar(&directorio[entrada], tabla.blq_inodos, &mapas, &sb);
        } else if (BuscaFich(directorio, destino) != -1) {
            printf("ERROR: El fichero %s ya existe\n", destino);
            continue;
        } else if (strcmp(orden, "rename") == 0) {
            strcpy(directorio[entrada].dir_nfich, destino);
        } else if (strcmp(orden, "copy") == 0) {
            int nuevo = Copiar(directorio, tabla.blq_inodos, &mapas, &sb,
                               disco, n, destino);
            if (nuevo == -1)
                continue;

            if (!GrabarDatos(fent, disco, &tabla.blq_inodos[nuevo])) {
                perror("ERROR al guardar los datos");
                fclose(fent);
                return 1;
            }
        }

        memcpy(disco[0].dato, &sb, sizeof sb);
        memcpy(disco[1].dato, &mapas, sizeof mapas);
        memcpy(disco[2].dato, &tabla, sizeof tabla);
        memcpy(disco[3].dato, directorio, sizeof directorio);

        if (!GrabarMetadatos(fent, disco)) {
            perror("ERROR al guardar los metadatos");
            fclose(fent);
            return 1;
        }
    }

    if (fclose(fent) != 0) {
        perror("particion.bin");
        return 1;
    }
    return 0;
}

int ParticionValida(EXT_SIMPLE_SUPERBLOCK *sb, EXT_BYTE_MAPS *mapas,
                    EXT_ENTRADA_DIR directorio[], EXT_SIMPLE_INODE inodos[])
{
    if (sb->s_block_size != SIZE_BLOQUE || sb->s_blocks_count != MAX_BLOQUES_PARTICION ||
        sb->s_inodes_count != MAX_INODOS || sb->s_first_data_block != PRIM_BLOQUE_DATOS ||
        directorio[0].dir_inodo != 2)
        return 0;

    for (int i = 1; i < MAX_FICHEROS; i++) {
        int n = directorio[i].dir_inodo;
        if (n == NULL_INODO)
            continue;
        if (n < 3 || n >= MAX_INODOS || mapas->bmap_inodos[n] != 1)
            return 0;
        if (memchr(directorio[i].dir_nfich, '\0', LEN_NFICH) == NULL)
            return 0;

        unsigned int cantidad = NumeroBloques(inodos[n].size_fichero);
        if (cantidad > MAX_NUMS_BLOQUE_INODO)
            return 0;

        for (unsigned int j = 0; j < MAX_NUMS_BLOQUE_INODO; j++) {
            int b = inodos[n].i_nbloque[j];
            if (j < cantidad) {
                if (b < PRIM_BLOQUE_DATOS || b >= MAX_BLOQUES_PARTICION ||
                    mapas->bmap_bloques[b] != 1)
                    return 0;
            } else if (b != NULL_BLOQUE) {
                return 0;
            }
        }
    }
    return 1;
}

void ContarLibres(EXT_SIMPLE_SUPERBLOCK *sb, EXT_BYTE_MAPS *mapas)
{
    sb->s_free_blocks_count = 0;
    for (int b = PRIM_BLOQUE_DATOS; b < MAX_BLOQUES_PARTICION; b++) {
        if (mapas->bmap_bloques[b] == 0)
            sb->s_free_blocks_count++;
    }

    sb->s_free_inodes_count = 0;
    for (int n = 3; n < MAX_INODOS; n++) {
        if (mapas->bmap_inodos[n] == 0)
            sb->s_free_inodes_count++;
    }
}

int ComprobarComando(char comando[], char orden[], char nombre[], char destino[])
{
    char extra;
    int campos = sscanf(comando, "%99s %99s %99s %c", orden, nombre, destino, &extra);
    if (campos < 1)
        return 0;

    for (int i = 0; orden[i] != '\0'; i++)
        orden[i] = tolower((unsigned char)orden[i]);

    int necesarios;
    if (strcmp(orden, "info") == 0 || strcmp(orden, "bytemaps") == 0 ||
        strcmp(orden, "dir") == 0 || strcmp(orden, "salir") == 0)
        necesarios = 1;
    else if (strcmp(orden, "imprimir") == 0 || strcmp(orden, "remove") == 0)
        necesarios = 2;
    else if (strcmp(orden, "rename") == 0 || strcmp(orden, "copy") == 0)
        necesarios = 3;
    else {
        puts("ERROR: Comando ilegal [bytemaps,copy,dir,info,imprimir,rename,remove,salir]");
        return 0;
    }

    if (campos != necesarios) {
        printf("ERROR: Número de argumentos incorrecto para %s\n", orden);
        return 0;
    }
    if ((campos >= 2 && strlen(nombre) >= LEN_NFICH) ||
        (campos == 3 && strlen(destino) >= LEN_NFICH)) {
        printf("ERROR: El nombre admite como máximo %d bytes\n", LEN_NFICH - 1);
        return 0;
    }
    if (campos == 3 && (strcmp(destino, ".") == 0 || strcmp(destino, "..") == 0 ||
                        strchr(destino, '/') != NULL)) {
        puts("ERROR: Nombre de destino no válido");
        return 0;
    }
    return 1;
}

int BuscaFich(EXT_ENTRADA_DIR directorio[], char nombre[])
{
    for (int i = 1; i < MAX_FICHEROS; i++) {
        if (directorio[i].dir_inodo != NULL_INODO &&
            strcmp(directorio[i].dir_nfich, nombre) == 0)
            return i;
    }
    return -1;
}

void LeeSuperBloque(EXT_SIMPLE_SUPERBLOCK *sb)
{
    printf("Bloque %u Bytes\n", sb->s_block_size);
    printf("inodos particion = %u\n", sb->s_inodes_count);
    printf("inodos libres = %u\n", sb->s_free_inodes_count);
    printf("Bloques particion = %u\n", sb->s_blocks_count);
    printf("Bloques libres = %u\n", sb->s_free_blocks_count);
    printf("Primer bloque de datos = %u\n", sb->s_first_data_block);
}

void Printbytemaps(EXT_BYTE_MAPS *mapas)
{
    printf("Inodos :");
    for (int i = 0; i < MAX_INODOS; i++)
        printf(" %d", mapas->bmap_inodos[i]);

    printf("\nBloques [0-24] :");
    for (int i = 0; i < 25; i++)
        printf(" %d", mapas->bmap_bloques[i]);
    printf("\n");
}

void Directorio(EXT_ENTRADA_DIR directorio[], EXT_SIMPLE_INODE inodos[])
{
    for (int i = 1; i < MAX_FICHEROS; i++) {
        int n = directorio[i].dir_inodo;
        if (n == NULL_INODO)
            continue;

        printf("%-17s tamaño:%u\tinodo:%d bloques:", directorio[i].dir_nfich,
               inodos[n].size_fichero, n);
        for (int j = 0; j < MAX_NUMS_BLOQUE_INODO; j++) {
            int bloque = inodos[n].i_nbloque[j];
            if (bloque != NULL_BLOQUE)
                printf(" %d", bloque);
        }
        printf("\n");
    }
}

unsigned int NumeroBloques(unsigned int bytes)
{
    unsigned int cantidad = bytes / SIZE_BLOQUE;
    if (bytes % SIZE_BLOQUE != 0)
        cantidad++;
    return cantidad;
}

void Imprimir(EXT_SIMPLE_INODE *inodo, EXT_DATOS disco[])
{
    unsigned int restantes = inodo->size_fichero;

    for (int i = 0; i < MAX_NUMS_BLOQUE_INODO && restantes > 0; i++) {
        int bloque = inodo->i_nbloque[i];
        if (bloque < PRIM_BLOQUE_DATOS || bloque >= MAX_BLOQUES_PARTICION) {
            puts("ERROR: Bloque de datos no válido");
            return;
        }

        unsigned int bytes = SIZE_BLOQUE;
        if (restantes < bytes)
            bytes = restantes;

        if (fwrite(disco[bloque].dato, 1, bytes, stdout) != bytes) {
            perror("ERROR al imprimir");
            return;
        }
        restantes -= bytes;
    }
    putchar('\n');
}

void Borrar(EXT_ENTRADA_DIR *entrada, EXT_SIMPLE_INODE inodos[],
            EXT_BYTE_MAPS *mapas, EXT_SIMPLE_SUPERBLOCK *sb)
{
    int n = entrada->dir_inodo;
    for (int i = 0; i < MAX_NUMS_BLOQUE_INODO; i++) {
        int bloque = inodos[n].i_nbloque[i];
        if (bloque != NULL_BLOQUE) {
            mapas->bmap_bloques[bloque] = 0;
            sb->s_free_blocks_count++;
            inodos[n].i_nbloque[i] = NULL_BLOQUE;
        }
    }

    inodos[n].size_fichero = 0;
    mapas->bmap_inodos[n] = 0;
    sb->s_free_inodes_count++;
    entrada->dir_nfich[0] = '\0';
    entrada->dir_inodo = NULL_INODO;
}

int Copiar(EXT_ENTRADA_DIR directorio[], EXT_SIMPLE_INODE inodos[],
           EXT_BYTE_MAPS *mapas, EXT_SIMPLE_SUPERBLOCK *sb,
           EXT_DATOS disco[], int origen, char nombre[])
{
    int entrada = 1;
    while (entrada < MAX_FICHEROS && directorio[entrada].dir_inodo != NULL_INODO)
        entrada++;

    int nuevo = 3;
    while (nuevo < MAX_INODOS && mapas->bmap_inodos[nuevo] != 0)
        nuevo++;

    if (entrada == MAX_FICHEROS || nuevo == MAX_INODOS) {
        puts("ERROR: No quedan entradas o inodos libres");
        return -1;
    }

    unsigned int cantidad = NumeroBloques(inodos[origen].size_fichero);
    if (cantidad > MAX_NUMS_BLOQUE_INODO || cantidad > sb->s_free_blocks_count) {
        puts("ERROR: No hay suficientes bloques libres");
        return -1;
    }

    int libres[MAX_NUMS_BLOQUE_INODO];
    unsigned int encontrados = 0;
    for (int b = PRIM_BLOQUE_DATOS; b < MAX_BLOQUES_PARTICION && encontrados < cantidad; b++) {
        if (mapas->bmap_bloques[b] == 0) {
            libres[encontrados] = b;
            encontrados++;
        }
    }
    if (encontrados != cantidad) {
        puts("ERROR: No hay suficientes bloques libres");
        return -1;
    }

    inodos[nuevo].size_fichero = inodos[origen].size_fichero;
    for (unsigned int i = 0; i < MAX_NUMS_BLOQUE_INODO; i++) {
        if (i < cantidad) {
            int anterior = inodos[origen].i_nbloque[i];
            int destino = libres[i];
            memcpy(disco[destino].dato, disco[anterior].dato, SIZE_BLOQUE);
            inodos[nuevo].i_nbloque[i] = destino;
            mapas->bmap_bloques[destino] = 1;
        } else {
            inodos[nuevo].i_nbloque[i] = NULL_BLOQUE;
        }
    }

    directorio[entrada].dir_inodo = nuevo;
    strcpy(directorio[entrada].dir_nfich, nombre);
    mapas->bmap_inodos[nuevo] = 1;
    sb->s_free_inodes_count--;
    sb->s_free_blocks_count -= cantidad;
    return nuevo;
}

int GrabarDatos(FILE *fich, EXT_DATOS disco[], EXT_SIMPLE_INODE *inodo)
{
    for (int i = 0; i < MAX_NUMS_BLOQUE_INODO; i++) {
        int bloque = inodo->i_nbloque[i];
        if (bloque == NULL_BLOQUE)
            break;

        if (fseek(fich, bloque * SIZE_BLOQUE, SEEK_SET) != 0)
            return 0;
        if (fwrite(disco[bloque].dato, SIZE_BLOQUE, 1, fich) != 1)
            return 0;
    }
    return 1;
}

int GrabarMetadatos(FILE *fich, EXT_DATOS disco[])
{
    for (int b = 0; b < PRIM_BLOQUE_DATOS; b++) {
        if (fseek(fich, b * SIZE_BLOQUE, SEEK_SET) != 0)
            return 0;
        if (fwrite(disco[b].dato, SIZE_BLOQUE, 1, fich) != 1)
            return 0;
    }
    return fflush(fich) == 0;
}
