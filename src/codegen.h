#ifndef CODEGEN_H
#define CODEGEN_H

#include "ast.h"

/*
 * codegen.h - Fase de traduccion Chapin (.gt) -> Nova (.nova)
 *
 * Recorre el AST ya validado y escribe un programa Nova equivalente en la
 * ruta indicada. El programa Nova resultante es consumible por el compilador
 * de Assets/Proyecto-Nova (`./nova <archivo>.nova`).
 */

/*
 * Registra un comentario del fuente (lo llama el lexer). `multilinea` indica
 * un bloque slash-asterisco; `linea` es la linea del ultimo caracter del token.
 */
void comentario_registrar(int linea, const char *texto, int multilinea);

/*
 * Traduce el AST `raiz` a codigo Nova y lo escribe en `ruta`.
 * Devuelve 0 si el archivo se escribio correctamente, -1 si no se pudo abrir.
 */
int traducir_a_nova(NodoAST *raiz, const char *ruta);

/* Traduce el AST a un programa C (ruta). 0 si ok, -1 si falla. */
int traducir_a_c(NodoAST *raiz, const char *ruta);

#endif
