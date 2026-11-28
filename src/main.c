#include <stdio.h>
#include "ast.h"
#include "symtab.h"
#include "codegen.h"

extern FILE *yyin;
extern int yylineno;
extern int yyparse(void);
extern NodoAST *raiz_ast;

int main(int argc, char **argv) {
    if (argc != 2) {
        fprintf(stderr, "Uso: %s <archivo.gt>\n", argv[0]);
        return 1;
    }

    yyin = fopen(argv[1], "r");
    if (!yyin) {
        perror("No se pudo abrir el archivo de entrada");
        return 1;
    }

    tabla_inicializar();
    yyparse();
    fclose(yyin);

    int total_errores = errores_lexicos + errores_sintacticos + errores_semanticos;
    if (total_errores > 0)
        fprintf(stderr, "\nSe encontraron errores: %d lexico(s), "
                        "%d sintactico(s), %d semantico(s). "
                        "Se traduce igualmente lo que se pudo reconocer.\n",
                errores_lexicos, errores_sintacticos, errores_semanticos);

    if (!raiz_ast) {
        fprintf(stderr, "No hay nada que traducir.\n");
        tabla_liberar();
        return 1;
    }

    printf("%s: %s\n\n", total_errores ? "Programa con errores" : "Programa aceptado", argv[1]);

    printf("=== Arbol de sintaxis abstracta (AST) ===\n\n");
    imprimir_ast(raiz_ast, 0);

    printf("\n=== Tabla de simbolos ===\n\n");
    tabla_imprimir();

    printf("\n=== Traduccion a Nova ===\n\n");
    if (traducir_a_nova(raiz_ast, "nova.nov") != 0) {
        perror("No se pudo generar nova.nov");
        liberar_ast(raiz_ast);
        tabla_liberar();
        return 1;
    }
    printf("Archivo 'nova.nov' generado correctamente.\n");

    printf("\n=== Traduccion a C ===\n\n");
    if (traducir_a_c(raiz_ast, "salida.c") != 0) {
        perror("No se pudo generar salida.c");
        liberar_ast(raiz_ast);
        tabla_liberar();
        return 1;
    }
    printf("Archivo 'salida.c' generado correctamente.\n");

    liberar_ast(raiz_ast);
    tabla_liberar();
    return total_errores > 0 ? 1 : 0;
}
