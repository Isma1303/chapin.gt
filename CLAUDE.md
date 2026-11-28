# CLAUDE.md

This file provides guidance to Claude Code (claude.ai/code) when working with code in this repository.

## Qué es esto

Compilador front-end del lenguaje **Chapin** (`.gt`, palabras clave guatemaltecas: `va pisto`, `va quetzal`, `shute`, `clavar`, `aguas`, `cabal`/`sino`, `brega`) escrito en C con Flex + Bison. Proyecto de curso (Compiladores 3CT0113, Grupo #5). Además de analizar, traduce a **Nova** (`nova.nov`). La documentación del proyecto (README.md) está en español; mantén ese idioma en mensajes y comentarios.

El contrato del lenguaje (tokens, BNF, precedencia) vive en un PDF fuera del repositorio; la gramática efectiva es `src/parser.y`.

## Comandos

```bash
make                        # genera ./chapin (bison -> build/parser.tab.*, flex -> build/lex.yy.c, cc)
make test                   # corre tests/valido.gt (debe pasar) y tests/invalido.gt (debe fallar)
./chapin tests/traduccion.gt   # ejecutar un solo archivo; imprime AST + tabla de símbolos y escribe nova.nov
make clean
```

No hay linter ni runner de pruebas: las "pruebas" son archivos `.gt` en `tests/` y se verifican por código de salida/salida impresa. `-Wall -Wextra` está activo.

## Arquitectura

Pipeline en `src/main.c`: `yyparse()` (lexer → parser, que construye el AST y llena la tabla de símbolos a la vez) → imprime AST y tabla y `codegen` escribe `nova.nov` y `salida.c` **aunque haya errores** (los errores se reportan en stderr y el programa sale con 1). Los errores sintácticos se recuperan con la regla `stmt: error SEMI`, que descarta la sentencia defectuosa y sigue con el resto.

- `src/lexer.l` / `src/parser.y`: se compilan a `build/` (ignorado por git). El lexer depende de `build/parser.tab.h` para los tokens.
- `src/ast.[ch]`: nodos del AST (`NodoAST`) e impresión indentada. El AST **no conserva paréntesis** ni distingue `Concat` de `Operacion` en `"texto" + var`.
- `src/symtab.[ch]`: tabla de símbolos global (lista enlazada, sin ámbitos). Las validaciones semánticas actuales son solo: declaración duplicada y uso de variable no declarada. El chequeo de tipos está pendiente.
- `src/codegen.[ch]`: traducción AST → Nova. Restricciones de Nova que la guían: declaraciones izadas al inicio (sin inicializador, `va pisto x = e;` se parte en `entero x;` + `x = e;`), `aguas(x)`/`clavar(x)` → `Lee(x);`, `cabal … sino (c)` → `Si (c) Primero … Entonces (c) Primero … sino Primero … fin`, `brega` → `mientras (c) Primero … fin` (sintaxis que se pidió, distinta de la hoja de Excel), inicializadores por defecto omitidos, paréntesis reconstruidos por precedencia. Tabla de correspondencia completa en README §4.1.

## Notas importantes

- Bison reporta **`12 reduce/reduce` conflictos: es esperado** (regla `expr -> expr PLUS CADENA` vs `factor -> CADENA`, por diseño del contrato). No intentes "arreglarlo" sin pedirlo.
- La gramática se prueba contra el Bison 2.3 de macOS; evita funciones exclusivas de Bison 3.x en `parser.y`.
- `.gitignore` excluye `build/`, `chapin`, `nova.nov`, `Assets/` (contiene el compilador Nova, `Assets/Proyecto-Nova/`, usado para validar la salida: `cd Assets/Proyecto-Nova && make && ./nova ../../nova.nov`) y `AGENTS.md`.
- `demo.gt` y `prueba.gt` en la raíz son programas de ejemplo sueltos, no parte de `make test`.
