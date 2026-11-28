/*
 * codegen.c - Traduccion Chapin (.gt) -> Nova (.nova)
 *
 * La gramatica de Nova impone que TODAS las declaraciones aparezcan antes de
 * cualquier sentencia (programa : declaraciones sentencias) y prohibe
 * inicializar en la declaracion (declaracion : tipo ID ';'). Chapin, en
 * cambio, permite intercalar declaraciones (incluso dentro de bloques) y
 * acepta `va tipo id = expr;`. Como la tabla de simbolos de Chapin es global
 * (sin ambitos), la traduccion:
 *
 *   1. iza todas las declaraciones al inicio del programa Nova, y
 *   2. convierte las declaraciones inicializadas en una asignacion en su
 *      posicion original.
 *
 * Constructos sin equivalente directo en Nova:
 *   - `aguas "texto";`  -> `imprimir("texto");`
 *   - `clavar(x);`      -> `Lee(x);`
 *   - `cabal (c) {..}`  -> `Si (c) Primero .. fin`; `sino cabal` -> `Entonces (c) Primero`
 *   - `brega (c) {..}`  -> `mientras (c) Primero .. fin`
 */
#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include "codegen.h"

static const char *tipo_nova(TipoDato t) {
    switch (t) {
        case TIPO_PISTO:   return "entero";
        case TIPO_QUETZAL: return "decimal";
        case TIPO_CUENTO:  return "texto";
        case TIPO_CHISPA:  return "booleano";
    }
    return "entero";
}

static void emitir_indent(FILE *f, int nivel) {
    for (int i = 0; i < nivel; i++) fputs("    ", f);
}

/* ---------- Comentarios del fuente ----------
 * El lexer los registra; el generador los vuelve a emitir como `//` (Nova no
 * tiene comentario multilinea) justo antes de la primera sentencia que empiece
 * en una linea posterior. */

typedef struct { int linea; char *texto; int multilinea; } Comentario;
static Comentario *comentarios = NULL;
static int num_comentarios = 0, cap_comentarios = 0, sig_comentario = 0;

/* Encabezados autogenerados por otras herramientas (p. ej. "Codigo Andante
 * generado por ...") no forman parte del programa y no se trasladan. */
static int es_banner_generado(const char *t) {
    return strstr(t, "generado por") || strstr(t, "Traduccion automatica") ||
           strstr(t, "Traducci\xc3\xb3n autom\xc3\xa1tica");
}

void comentario_registrar(int linea, const char *texto, int multilinea) {
    if (es_banner_generado(texto)) return;
    if (num_comentarios == cap_comentarios) {
        cap_comentarios = cap_comentarios ? cap_comentarios * 2 : 16;
        comentarios = realloc(comentarios, cap_comentarios * sizeof *comentarios);
        if (!comentarios) { perror("realloc"); exit(1); }
    }
    int saltos = 0;
    for (const char *p = texto; *p; p++) if (*p == '\n') saltos++;
    comentarios[num_comentarios].linea = linea - saltos; /* linea de inicio */
    comentarios[num_comentarios].texto = strdup(texto);
    comentarios[num_comentarios].multilinea = multilinea;
    num_comentarios++;
}

static void emitir_linea_comentario(FILE *f, int nivel, const char *ini, size_t n) {
    while (n && (*ini == ' ' || *ini == '\t')) { ini++; n--; }
    while (n && (ini[n - 1] == ' ' || ini[n - 1] == '\t' || ini[n - 1] == '\r')) n--;
    if (n == 0) return;
    emitir_indent(f, nivel);
    if (n >= 2 && ini[0] == '/' && ini[1] == '/') fprintf(f, "%.*s\n", (int) n, ini);
    else fprintf(f, "// %.*s\n", (int) n, ini);
}

/* Emite los comentarios pendientes que empiezan antes de `linea` (0 = todos). */
static void emitir_comentarios(FILE *f, int nivel, int linea) {
    while (sig_comentario < num_comentarios &&
           (linea == 0 || comentarios[sig_comentario].linea < linea)) {
        Comentario *c = &comentarios[sig_comentario++];
        char *txt = c->texto;
        if (c->multilinea) {
            /* Un solo `//` al inicio y uno al final; los saltos internos se conservan. */
            const char *ini = txt + 2;                 /* quita slash-asterisco inicial */
            size_t n = strlen(txt) - 4;                /* y asterisco-slash final */
            while (n && isspace((unsigned char) *ini)) { ini++; n--; }
            while (n && isspace((unsigned char) ini[n - 1])) n--;
            if (n == 0) continue;
            emitir_indent(f, nivel);
            fprintf(f, "// %.*s //\n", (int) n, ini);
        } else {
            emitir_linea_comentario(f, nivel, txt, strlen(txt));
        }
    }
}

/* ---------- Pasada 1: recolectar e izar declaraciones ---------- */

static void recolectar_decls(NodoAST *nodo, FILE *f) {
    if (!nodo) return;
    switch (nodo->tipo) {
        case NODO_PROGRAMA:
        case NODO_BLOQUE:
            for (int i = 0; i < nodo->num_hijos; i++)
                recolectar_decls(nodo->hijos[i], f);
            break;
        case NODO_DECL:
            fprintf(f, "%s %s;\n", tipo_nova(nodo->tipo_dato), nodo->nombre);
            break;
        case NODO_IF:
            recolectar_decls(nodo->cuerpo, f);
            recolectar_decls(nodo->cuerpo_sino, f);
            break;
        case NODO_WHILE:
            recolectar_decls(nodo->cuerpo, f);
            break;
        default:
            break;
    }
}

/* ---------- Emision de expresiones ---------- */

static void emitir_expr(NodoAST *nodo, FILE *f);

/*
 * Emite un operando. El AST de Chapin descarta los parentesis originales, asi
 * que reconstruimos la precedencia envolviendo las subexpresiones compuestas
 * (operadores binarios/relacionales, concatenacion y negacion).
 */
static void emitir_operando(NodoAST *nodo, FILE *f) {
    if (!nodo) return;
    switch (nodo->tipo) {
        case NODO_OP_BINARIA:
        case NODO_OP_RELACIONAL:
        case NODO_CONCAT:
        case NODO_NEGACION:
            fputc('(', f);
            emitir_expr(nodo, f);
            fputc(')', f);
            break;
        default:
            emitir_expr(nodo, f);
            break;
    }
}

/* Nova exige decimales con punto y sin exponente: DIGITO+ "." DIGITO+ */
static void emitir_real(FILE *f, double v) {
    char buf[400];
    snprintf(buf, sizeof buf, "%.10f", v);
    /* recortar ceros finales, dejando al menos un digito tras el punto */
    size_t n = strlen(buf);
    while (n > 0 && buf[n - 1] == '0' && buf[n - 2] != '.') buf[--n] = '\0';
    fputs(buf, f);
}

/* Nova reconoce cadenas con comillas y escapes \" y \\ */
static void emitir_cadena(FILE *f, const char *s) {
    fputc('"', f);
    for (const char *p = s; p && *p; p++) {
        if (*p == '"' || *p == '\\') fputc('\\', f);
        fputc(*p, f);
    }
    fputc('"', f);
}

static void emitir_expr(NodoAST *nodo, FILE *f) {
    if (!nodo) return;
    switch (nodo->tipo) {
        case NODO_OP_BINARIA:
        case NODO_OP_RELACIONAL:
            emitir_operando(nodo->izq, f);
            fprintf(f, " %s ", nodo->operador);
            emitir_operando(nodo->der, f);
            break;
        case NODO_CONCAT:
            emitir_operando(nodo->izq, f);
            fputs(" + ", f);
            emitir_operando(nodo->der, f);
            break;
        case NODO_NEGACION:
            fputc('-', f);
            emitir_operando(nodo->expr, f);
            break;
        case NODO_ID:
            fputs(nodo->nombre, f);
            break;
        case NODO_ENTERO:
            fprintf(f, "%d", nodo->val_entero);
            break;
        case NODO_REAL:
            emitir_real(f, nodo->val_real);
            break;
        case NODO_CADENA:
            emitir_cadena(f, nodo->val_cadena);
            break;
        case NODO_BOOL:
            fputs(nodo->val_entero ? "verdadero" : "falso", f);
            break;
        default:
            break;
    }
}

/* ---------- Pasada 2: emitir sentencias ---------- */

static void emitir_sentencias(NodoAST *nodo, FILE *f, int nivel);

/* Grupo de una sentencia, para separar con linea en blanco al cambiar de grupo. */
static int grupo_sentencia(NodoAST *n) {
    switch (n->tipo) {
        case NODO_DECL: case NODO_ASIGNACION: return 0;
        case NODO_CLAVAR: return 1;
        case NODO_SHUTE: case NODO_AGUAS: return 2;
        case NODO_IF: case NODO_WHILE: return 3;
        default: return -1;
    }
}
static int grupo_previo = -1;

/* Valor por defecto de Nova (0, 0.0, "", falso): su asignacion inicial sobra. */
static int init_es_defecto(NodoAST *e) {
    if (!e) return 1;
    switch (e->tipo) {
        case NODO_ENTERO: case NODO_BOOL: return e->val_entero == 0;
        case NODO_REAL:   return e->val_real == 0.0;
        case NODO_CADENA: return e->val_cadena && e->val_cadena[0] == '\0';
        default: return 0;
    }
}

/* Una declaracion solo emite sentencia si su inicializador no es el defecto. */
static int emite_sentencia(NodoAST *n) {
    return !(n->tipo == NODO_DECL && init_es_defecto(n->expr));
}

/*
 * Nova: `Si (c) Primero ... Entonces (c2) Primero ... sino Primero ... fin`.
 * Un sino cuyo cuerpo es solo otro `cabal` se encadena como `Entonces`, con un
 * unico `fin` al final (lo escribe quien llama).
 */
static void emitir_if(NodoAST *n, FILE *f, int nivel, int encadenado) {
    emitir_indent(f, nivel);
    fputs(encadenado ? "Entonces (" : "Si (", f);
    emitir_expr(n->condicion, f);
    fputs(") Primero\n", f);
    emitir_sentencias(n->cuerpo, f, nivel + 1);
    NodoAST *s = n->cuerpo_sino;
    if (!s) return;
    if (s->tipo == NODO_BLOQUE && s->num_hijos == 1 && s->hijos[0]->tipo == NODO_IF) {
        emitir_if(s->hijos[0], f, nivel, 1);
    } else {
        emitir_indent(f, nivel);
        fputs("sino Primero\n", f);
        emitir_sentencias(s, f, nivel + 1);
    }
}

static void emitir_sentencias(NodoAST *nodo, FILE *f, int nivel) {
    if (!nodo) return;
    if (nodo->tipo != NODO_PROGRAMA && nodo->tipo != NODO_BLOQUE) {
        if (!emite_sentencia(nodo)) return;
        if (nivel == 0) {
            int g = grupo_sentencia(nodo);
            if (grupo_previo >= 0 && (g != grupo_previo || g == 3)) fputc('\n', f);
            grupo_previo = g;
        }
        emitir_comentarios(f, nivel, nodo->linea);
    }
    switch (nodo->tipo) {
        case NODO_PROGRAMA:
        case NODO_BLOQUE:
            for (int i = 0; i < nodo->num_hijos; i++)
                emitir_sentencias(nodo->hijos[i], f, nivel);
            break;
        case NODO_DECL:
            /* La declaracion ya se izo; aqui solo va la inicializacion. */
            if (nodo->expr && !init_es_defecto(nodo->expr)) {
                emitir_indent(f, nivel);
                fprintf(f, "%s = ", nodo->nombre);
                emitir_expr(nodo->expr, f);
                fputs(";\n", f);
            }
            break;
        case NODO_ASIGNACION:
            emitir_indent(f, nivel);
            fprintf(f, "%s = ", nodo->nombre);
            emitir_expr(nodo->expr, f);
            fputs(";\n", f);
            break;
        case NODO_AGUAS:
            emitir_indent(f, nivel);
            fputs("imprimir(", f);
            emitir_cadena(f, nodo->val_cadena);
            fputs(");\n", f);
            break;
        case NODO_CLAVAR:
            emitir_indent(f, nivel);
            fprintf(f, "Lee(%s);\n", nodo->nombre);
            break;
        case NODO_SHUTE:
            emitir_indent(f, nivel);
            fputs("imprimir(", f);
            emitir_expr(nodo->expr, f);
            fputs(");\n", f);
            break;
        case NODO_IF:
            emitir_if(nodo, f, nivel, 0);
            emitir_indent(f, nivel);
            fputs("fin\n", f);
            break;
        case NODO_WHILE:
            emitir_indent(f, nivel);
            fputs("mientras (", f);
            emitir_expr(nodo->condicion, f);
            fputs(") Primero\n", f);
            emitir_sentencias(nodo->cuerpo, f, nivel + 1);
            emitir_indent(f, nivel);
            fputs("fin\n", f);
            break;
        default:
            break;
    }
}

int traducir_a_nova(NodoAST *raiz, const char *ruta) {
    FILE *f = fopen(ruta, "w");
    if (!f) return -1;

    /* Comentarios de cabecera (antes de la primera sentencia). */
    sig_comentario = 0;
    grupo_previo = -1;
    if (raiz) {
        int primera = 0; /* linea de la primera sentencia que no es solo declaracion */
        for (int i = 0; i < raiz->num_hijos && !primera; i++)
            if (emite_sentencia(raiz->hijos[i])) primera = raiz->hijos[i]->linea;
        if (primera) emitir_comentarios(f, 0, primera);
    }

    /* 1. Declaraciones izadas al inicio del programa Nova. */
    recolectar_decls(raiz, f);

    /* Separador entre la seccion de declaraciones y la de sentencias. */
    fputc('\n', f);

    /* 2. Sentencias en su orden original. */
    emitir_sentencias(raiz, f, 0);
    if (sig_comentario < num_comentarios && grupo_previo >= 0) fputc('\n', f);
    emitir_comentarios(f, 0, 0); /* comentarios finales */

    if (fclose(f) != 0) return -1;
    return 0;
}

/* =====================================================================
 * Traduccion Chapin (.gt) -> C
 *
 * pisto -> int, quetzal -> double. Todas las variables se declaran al
 * inicio de main (la tabla de simbolos de Chapin es global) inicializadas
 * a 0. `shute(...)` con "+" sobre cadenas se aplana a un printf; `aguas`
 * es printf de la cadena; `clavar(x)` es scanf.
 * ===================================================================== */
#include "symtab.h"

static TipoDato tipo_de_id(NodoAST *n) {
    Simbolo *s = tabla_buscar(n->nombre);
    return s ? s->tipo : TIPO_PISTO;
}

static int expr_es_cadena(NodoAST *n) {
    if (!n) return 0;
    if (n->tipo == NODO_CADENA || n->tipo == NODO_CONCAT) return 1;
    if (n->tipo == NODO_ID && tipo_de_id(n) == TIPO_CUENTO) return 1;
    if (n->tipo == NODO_OP_BINARIA && strcmp(n->operador, "+") == 0)
        return expr_es_cadena(n->izq) || expr_es_cadena(n->der);
    return 0;
}

static int expr_es_real(NodoAST *n) {
    if (!n) return 0;
    switch (n->tipo) {
        case NODO_REAL: return 1;
        case NODO_ID: return tipo_de_id(n) == TIPO_QUETZAL;
        case NODO_NEGACION: return expr_es_real(n->expr);
        case NODO_OP_BINARIA: return expr_es_real(n->izq) || expr_es_real(n->der);
        default: return 0;
    }
}

static void c_cadena(FILE *f, const char *s, int escapar_pct) {
    for (const char *p = s; p && *p; p++) {
        if (*p == '"' || *p == '\\') fputc('\\', f);
        if (*p == '%' && escapar_pct) fputc('%', f);
        if (*p == '\n') { fputs("\\n", f); continue; }
        fputc(*p, f);
    }
}

static void c_expr(NodoAST *nodo, FILE *f);

static void c_operando(NodoAST *nodo, FILE *f) {
    int compuesto = nodo && (nodo->tipo == NODO_OP_BINARIA ||
                             nodo->tipo == NODO_OP_RELACIONAL ||
                             nodo->tipo == NODO_NEGACION);
    if (compuesto) fputc('(', f);
    c_expr(nodo, f);
    if (compuesto) fputc(')', f);
}

static void c_expr(NodoAST *nodo, FILE *f) {
    if (!nodo) return;
    switch (nodo->tipo) {
        case NODO_OP_BINARIA:
        case NODO_OP_RELACIONAL:
            c_operando(nodo->izq, f);
            fprintf(f, " %s ", nodo->operador);
            c_operando(nodo->der, f);
            break;
        case NODO_NEGACION: fputc('-', f); c_operando(nodo->expr, f); break;
        case NODO_ID:       fputs(nodo->nombre, f); break;
        case NODO_ENTERO:   fprintf(f, "%d", nodo->val_entero); break;
        case NODO_REAL:     emitir_real(f, nodo->val_real); break;
        case NODO_CADENA:
            fputc('"', f); c_cadena(f, nodo->val_cadena, 0); fputc('"', f);
            break;
        case NODO_BOOL:     fputs(nodo->val_entero ? "1" : "0", f); break;
        default: break;
    }
}

static int es_cuento(NodoAST *n) { return n->tipo == NODO_ID && tipo_de_id(n) == TIPO_CUENTO; }
static int es_chispa(NodoAST *n) { return n->tipo == NODO_ID && tipo_de_id(n) == TIPO_CHISPA; }

/* Aplana una cadena de "+" con operandos cadena en piezas para printf. */
#define MAX_PIEZAS 64
static void aplanar(NodoAST *n, NodoAST **piezas, int *np) {
    if (n && (n->tipo == NODO_CONCAT ||
              (n->tipo == NODO_OP_BINARIA && strcmp(n->operador, "+") == 0 &&
               expr_es_cadena(n)))) {
        aplanar(n->izq, piezas, np);
        aplanar(n->der, piezas, np);
    } else if (*np < MAX_PIEZAS) {
        piezas[(*np)++] = n;
    }
}

static void c_shute(NodoAST *e, FILE *f) {
    NodoAST *piezas[MAX_PIEZAS];
    int np = 0;
    if (expr_es_cadena(e)) aplanar(e, piezas, &np);
    else piezas[np++] = e;

    fputs("printf(\"", f);
    for (int i = 0; i < np; i++) {
        NodoAST *p = piezas[i];
        if (p->tipo == NODO_CADENA) c_cadena(f, p->val_cadena, 1);
        else if (p->tipo == NODO_BOOL) fputs(p->val_entero ? "de_ley" : "nel", f);
        else if (es_cuento(p) || es_chispa(p)) fputs("%s", f);
        else fputs(expr_es_real(p) ? "%g" : "%d", f);
    }
    fputs("\\n\"", f);
    for (int i = 0; i < np; i++) {
        NodoAST *p = piezas[i];
        if (p->tipo == NODO_CADENA || p->tipo == NODO_BOOL) continue;
        fputs(", ", f);
        if (es_chispa(p)) {
            fputc('(', f); c_expr(p, f); fputs(") ? \"de_ley\" : \"nel\"", f);
        } else {
            c_expr(p, f);
        }
    }
    fputs(");\n", f);
}

static void c_decls(NodoAST *n, FILE *f) {
    if (!n) return;
    switch (n->tipo) {
        case NODO_PROGRAMA:
        case NODO_BLOQUE:
            for (int i = 0; i < n->num_hijos; i++) c_decls(n->hijos[i], f);
            break;
        case NODO_DECL:
            switch (n->tipo_dato) {
                case TIPO_QUETZAL: fprintf(f, "    double %s = 0;\n", n->nombre); break;
                case TIPO_CUENTO:  fprintf(f, "    const char *%s = \"\";\n", n->nombre); break;
                default:           fprintf(f, "    int %s = 0;\n", n->nombre); break;
            }
            break;
        case NODO_IF: c_decls(n->cuerpo, f); c_decls(n->cuerpo_sino, f); break;
        case NODO_WHILE: c_decls(n->cuerpo, f); break;
        default: break;
    }
}

static void c_sentencias(NodoAST *n, FILE *f, int nivel) {
    if (!n) return;
    switch (n->tipo) {
        case NODO_PROGRAMA:
        case NODO_BLOQUE:
            for (int i = 0; i < n->num_hijos; i++) c_sentencias(n->hijos[i], f, nivel);
            break;
        case NODO_DECL:
        case NODO_ASIGNACION:
            if (n->expr) {
                emitir_indent(f, nivel);
                fprintf(f, "%s = ", n->nombre);
                c_expr(n->expr, f);
                fputs(";\n", f);
            }
            break;
        case NODO_AGUAS:
            emitir_indent(f, nivel);
            fputs("printf(\"", f);
            c_cadena(f, n->val_cadena, 1);
            fputs("\\n\");\n", f);
            break;
        case NODO_CLAVAR: {
            Simbolo *s = tabla_buscar(n->nombre);
            emitir_indent(f, nivel);
            if (s && s->tipo == TIPO_CUENTO)
                fprintf(f, "{ static char b[256]; scanf(\"%%255s\", b); %s = b; }\n", n->nombre);
            else
                fprintf(f, "scanf(\"%s\", &%s);\n",
                        s && s->tipo == TIPO_QUETZAL ? "%lf" : "%d", n->nombre);
            break;
        }
        case NODO_SHUTE:
            emitir_indent(f, nivel);
            c_shute(n->expr, f);
            break;
        case NODO_IF:
            emitir_indent(f, nivel);
            fputs("if (", f); c_expr(n->condicion, f); fputs(") {\n", f);
            c_sentencias(n->cuerpo, f, nivel + 1);
            emitir_indent(f, nivel);
            if (n->cuerpo_sino) {
                fputs("} else {\n", f);
                c_sentencias(n->cuerpo_sino, f, nivel + 1);
                emitir_indent(f, nivel);
            }
            fputs("}\n", f);
            break;
        case NODO_WHILE:
            emitir_indent(f, nivel);
            fputs("while (", f); c_expr(n->condicion, f); fputs(") {\n", f);
            c_sentencias(n->cuerpo, f, nivel + 1);
            emitir_indent(f, nivel);
            fputs("}\n", f);
            break;
        default: break;
    }
}

int traducir_a_c(NodoAST *raiz, const char *ruta) {
    FILE *f = fopen(ruta, "w");
    if (!f) return -1;
    fputs("#include <stdio.h>\n\nint main(void) {\n", f);
    c_decls(raiz, f);
    fputc('\n', f);
    c_sentencias(raiz, f, 1);
    fputs("    return 0;\n}\n", f);
    return fclose(f) != 0 ? -1 : 0;
}
