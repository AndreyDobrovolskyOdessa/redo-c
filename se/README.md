# `redo-c` simplified edition

`redo-c-se` is minimal version of `redo-c-fest`.

New hashes are stored as placeholders, like for missing target files. Existing hashes are processed normally and are written-through in case matching target's date. This behaviour is an equivalent of `-s` option always on. `redo-c-se` is not able to write logs and process the roadmaps. Loop dependencies are seen as BUSY targets.

Parallel builds are possible using parallel_depends_on(), see [samples/parallel/playground/recipe](../samples/parallel/playground/recipe).

Just for fun build `redo-c-se` with

    gcc -c -Os -o redo.o redo.c
    tcc -o redo redo.o

especially in 32-bit version.
 
