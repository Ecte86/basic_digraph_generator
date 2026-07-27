# basic-digraph

`basic-digraph` converts old-style numbered BASIC source into a Graphviz
directed graph showing its line-to-line control flow.

## Build

```sh
make
```

## Use

```sh
./basic-digraph program.bas > program.dot
./basic-digraph -o program.dot program.bas
cat program.bas | ./basic-digraph | dot -Tsvg > program.svg
```

When an input filename is supplied without `-o`, the output is written beside
it with a `.dot` extension: `program.bas` automatically becomes `program.dot`.
When input comes from stdin, output remains on stdout.

Input lines must begin with a line number. The input can contain ordinary
fall-through code as well as `GOTO`, `GOSUB`, `IF ... THEN <line>`, and
`ON ... GOTO/GOSUB <line>, <line>, ...`. `END`, `STOP`, and `RETURN` are
treated as terminal lines. QBasic apostrophe comments and `REM` comments are
ignored when looking for control-flow keywords; apostrophes inside strings are
preserved.

For conditional lines, the branch to the `THEN` target is labelled with the
condition and the fall-through edge is labelled with its comparison inverse;
for example, `IF A < 5 THEN GOTO 50` produces labels `A<5` and `A>=5`.
