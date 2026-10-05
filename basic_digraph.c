#include <ctype.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

/* One numbered BASIC source line. */
typedef struct {
    long number;
    char *text;
} BasicLine;

/* A directed control-flow edge, optionally labelled for a conditional. */
typedef struct {
    BasicLine *items;
    size_t count;
    size_t capacity;
} Program;

typedef struct {
    long from;
    long to;
    char *label;
} Edge;

typedef struct {
    Edge *items;
    size_t count;
    size_t capacity;
} EdgeList;

/**
 * Report an error to stderr and continue.
 * @param message The error message to print.
 */
static void print_error(const char *message) {
    fprintf(stderr, "basic-digraph: %s\n", message);
}

/**
 * Report a fatal error to stderr and stop before producing partial
 * output.
 * @param message The error message to print.
 * @return Never returns.
 */
static void die(const char *message) {
    print_error(message);
    exit(EXIT_FAILURE);
}

/**
 * Copy a string, allocating memory for it.
 *
 *
 * @param value The string to copy.
 * @return A pointer to the copy.
 */
static char *copy_string(const char *value) {
    size_t length = strlen(value) + 1;
    char *copy = malloc(length);
    if (!copy) die("out of memory");
    memcpy(copy, value, length);
    return copy;
}

/**
 * Append a source line, growing the array geometrically as needed.
 *
 * @param program The program to add to.
 * @param number The line number.
 * @param text The line text.
 */
static void add_line(Program *program, long number, const char *text) {
    if (program->count == program->capacity) {
        size_t next = program->capacity ? program->capacity * 2 : 32;
        BasicLine *items = realloc(program->items, next * sizeof(*items));
        if (!items) die("out of memory");
        program->items = items;
        program->capacity = next;
    }
    program->items[program->count++] = (BasicLine){
        .number = number,
        .text = copy_string(text)
    };
}

/**
 * Add an edge unless the same pair of line numbers is already present.
 *
 * @param edges The edge list.
 * @param from The line number of the edge's source.
 * @param to The line number of the edge's destination.
 * @param label The edge's label.
 */
static void add_edge(EdgeList *edges, long from, long to, const char *label) {
    for (size_t i = 0; i < edges->count; ++i)
        if (edges->items[i].from == from && edges->items[i].to == to) return;

    if (edges->count == edges->capacity) {
        size_t next = edges->capacity ? edges->capacity * 2 : 64;
        Edge *items = realloc(edges->items, next * sizeof(*items));
        if (!items) die("out of memory");
        edges->items = items;
        edges->capacity = next;
    }
    edges->items[edges->count++] = (Edge){
        from, to, label ? copy_string(label) : NULL
    };
}

/**
 * Match a BASIC keyword without matching the same letters inside an
 * identifier.
 *
 * @param at The string to search.
 * @param word The word to match.
 * @return 1 if the word matches, 0 otherwise.
 */
static int same_word(const char *at, const char *word) {
    size_t length = strlen(word);
    if (strncasecmp(at, word, length) != 0) return 0;
    return !isalnum((unsigned char)at[length]) && at[length] != '_';
}

/**
 * Find the end of the part of a BASIC line that can contain statements.
 *
 * QBASIC uses an apostrophe to start a comment anywhere outside a string.
 * REM starts a comment when it begins a statement (at the start of the line
 * or after a statement separator).  Keeping this logic here means all of the
 * control-flow keyword searches agree about what is executable source.
 *
 * @param text The BASIC line to search.
 * @return The first character after the comment.
 */
static const char *comment_start(const char *text) {
    int in_string = 0;
    int statement_start = 1;
    for (const char *p = text; *p; ++p) {
        if (*p == '"') {
            if (in_string && p[1] == '"') {
                /* BASIC escapes a quote in a string by doubling it. */
                ++p;
            } else {
                in_string = !in_string;
            }
            continue;
        }
        if (in_string) continue;
        if (*p == '\'') return p;
        if (*p == ':') {
            statement_start = 1;
            continue;
        }
        if (statement_start && same_word(p, "REM")) return p;
        if (!isspace((unsigned char)*p)) statement_start = 0;
    }
    return NULL;
}

/**
 * Find the first occurrence of a keyword outside strings and comments.
 *
 * @param text The text to search.
 * @param word The word to search for.
 * @return The first occurrence of the word, or NULL if not found.
 */
static const char *find_word(const char *text, const char *word) {
    const char *end = comment_start(text);
    if (!end) end = text + strlen(text);
    int in_string = 0;
    for (const char *p = text; p < end; ++p) {
        if (*p == '"') {
            if (in_string && p + 1 < end && p[1] == '"') {
                /* BASIC escapes a quote in a string by doubling it. */
                ++p;
            } else {
                in_string = !in_string;
            }
            continue;
        }
        if (in_string) continue;
        if ((p == text || !isalnum((unsigned char)p[-1])) && same_word(p, word))
            return p;
    }
    return NULL;
}

/**
 * Read a line number or branch target, allowing whitespace before the
 * number.
 *
 * @param p pointer to the start of the number
 * @param number pointer to the long to store the number in
 * @return pointer to the first character after the number, or NULL if the
 * number is invalid
 */
static const char *read_number(const char *p, long *number) {
    char *end;
    while (isspace((unsigned char)*p)) ++p;
    errno = 0;
    long value = strtol(p, &end, 10);
    if (p == end || errno == ERANGE) return NULL;
    *number = value;
    return end;
}

/**
 * Parse one target, or a comma-separated target list used by ON ... GOTO.
 *
 * @param p pointer to the start of the target
 * @param edges pointer to the list of edges
 * @param comma_list true if the target list is comma-separated
 * @param label the label of the target, or NULL if the target is unnamed
 *
 */
static void add_targets_after(const char *p, long from, EdgeList *edges,
                              int comma_list,
                              const char *label) {
    long target;
    p = read_number(p, &target);
    if (!p) return;
    add_edge(edges, from, target, label);
    if (!comma_list) return;

    while (*p) {
        while (isspace((unsigned char)*p)) ++p;
        if (*p != ',') return;
        p = read_number(p + 1, &target);
        if (!p) return;
        add_edge(edges, from, target, label);
    }
}

/**
 * Remove spaces from an IF condition for compact edge labels
 * such as A<5.
 *
 * @param start start of the condition
 * @param end end of the condition
 * @return the compacted condition
 */
static char *compact_condition(const char *start, const char *end) {
    size_t length = 0;
    for (const char *p = start; p < end; ++p)
        if (!isspace((unsigned char)*p)) ++length;
    char *condition = malloc(length + 1);
    if (!condition) die("out of memory");
    char *out = condition;
    for (const char *p = start; p < end; ++p)
        if (!isspace((unsigned char)*p)) *out++ = *p;
    *out = '\0';
    return condition;
}

/**
 * Produce the condition for the fall-through edge of a simple
 * comparison.
 *
 * @param condition the condition to negate
 * @return the negated condition
 */
static char *negate_condition(const char *condition) {
    const char *operator = strpbrk(condition, "<>=");
    if (!operator) {
        size_t length = strlen(condition) + 7;
        char *result = malloc(length);
        if (!result) die("out of memory");
        snprintf(result, length, "NOT(%s)", condition);
        return result;
    }

    const char *replacement;
    size_t operator_length;
    if (operator[0] == '<' && operator[1] == '=') {
        replacement = ">";
        operator_length = 2;
    } else if (operator[0] == '>' && operator[1] == '=') {
        replacement = "<";
        operator_length = 2;
    } else if (operator[0] == '<' && operator[1] == '>') {
        replacement = "=";
        operator_length = 2;
    } else if (operator[0] == '<') {
        replacement = ">=";
        operator_length = 1;
    } else if (operator[0] == '>') {
        replacement = "<=";
        operator_length = 1;
    } else {
        replacement = "<>";
        operator_length = 1;
    }

    size_t prefix_length = (size_t) (operator - condition);
    size_t suffix_length = strlen(operator + operator_length);
    size_t length = prefix_length + strlen(replacement) + suffix_length + 1;
    char *result = malloc(length);
    if (!result) die("out of memory");
    memcpy(result, condition, prefix_length);
    strcpy(result + prefix_length, replacement);
    strcpy(result + prefix_length + strlen(replacement),
           operator + operator_length);
    return result;
}

/**
 * Convert BASIC statements into explicit and implicit control-flow
 * edges.
 *
 * @param program The program to parse
 * @param edges The list of edges to populate
 */
static void parse_edges(const Program *program, EdgeList *edges) {
    for (size_t i = 0; i < program->count; ++i) {
        const BasicLine *line = &program->items[i];
        const char *goto_word = find_word(line->text, "GOTO");
        const char *gosub_word = find_word(line->text, "GOSUB");
        const char *then_word = find_word(line->text, "THEN");
        const char *on_word = find_word(line->text, "ON");
        int has_unconditional_goto =
                goto_word && !then_word && (!on_word || on_word > goto_word);
        int has_terminal = find_word(line->text, "END") ||
                           find_word(line->text, "STOP") ||
                           find_word(line->text, "RETURN");
        char *true_label = NULL;
        char *false_label = NULL;

        if (then_word) {
            const char *if_word = find_word(line->text, "IF");
            if (if_word && if_word < then_word) {
                true_label = compact_condition(if_word + 2, then_word);
                false_label = negate_condition(true_label);
            }
        }

        if (on_word) {
            const char *on_goto = find_word(on_word, "GOTO");
            const char *on_gosub = find_word(on_word, "GOSUB");
            if (on_goto)
                add_targets_after(on_goto + 4, line->number, edges, 1,
                                  NULL);
            else if (on_gosub)
                add_targets_after(
                    on_gosub + 5, line->number, edges, 1, NULL);
        } else if (goto_word && !then_word) {
            add_targets_after(goto_word + 4, line->number, edges, 0, NULL);
        }
        if (then_word) {
            const char *target = then_word + 4;
            while (isspace((unsigned char)*target)) ++target;
            if (same_word(target, "GOTO")) target += 4;
            else if (same_word(target, "GOSUB")) target += 5;
            add_targets_after(target, line->number, edges, 0, true_label);
        }
        if (gosub_word && (!goto_word || gosub_word < goto_word))
            add_targets_after(gosub_word + 5, line->number, edges, 0, NULL);

        /* IF branches and GOSUB calls return to the next source line. */
        if (i + 1 < program->count && !has_unconditional_goto && !has_terminal)
            add_edge(edges, line->number, program->items[i + 1].number,
                     false_label);
        free(true_label);
        free(false_label);
    }
}

/**
 * Write a quoted DOT string, escaping characters meaningful to
 * Graphviz.
 *
 * @param out  The output file.
 * @param text The string to emit.
 */
static void print_dot_string(FILE *out, const char *text) {
    fputc('"', out);
    for (; *text; ++text) {
        if (*text == '"' || *text == '\\') fputc('\\', out);
        if (*text == '\n' || *text == '\r') continue;
        fputc(*text, out);
    }
    fputc('"', out);
}

/**
 * Emit one source line as a Graphviz node.
 *
 * @param out  The output file.
 * @param number The line number.
 * @param text The line text.
 */
static void print_node(FILE *out, long number, const char *text) {
    fprintf(out, "  line_%ld [label=", number);
    print_dot_string(out, text);
    fprintf(out, "];\n");
}

/**
 * Emit the complete directed graph.
 *
 * @param out  The output file.
 * @param program The program.
 * @param edges The edges.
 */
static void write_dot(FILE *out, const Program *program,
                      const EdgeList *edges) {
    fprintf(
        out,
        "digraph basic_program {\n  rankdir=TB;\n  node [shape=box, fontname=\"monospace\"];\n");
    for (size_t i = 0; i < program->count; ++i) {
        int length = snprintf(NULL, 0, "%ld: %s", program->items[i].number,
                              program->items[i].text);
        if (length < 0) die("could not format node label");
        char *label = malloc((size_t) length + 1);
        if (!label) die("out of memory");
        snprintf(label, (size_t) length + 1, "%ld: %s",
                 program->items[i].number,
                 program->items[i].text);
        print_node(out, program->items[i].number, label);
        free(label);
    }
    for (size_t i = 0; i < edges->count; ++i) {
        fprintf(out, "  line_%ld -> line_%ld", edges->items[i].from,
                edges->items[i].to);
        if (edges->items[i].label) {
            fputs(" [label=", out);
            print_dot_string(out, edges->items[i].label);
            fputc(']', out);
        }
        fputs(";\n", out);
    }
    fputs("}\n", out);
}

/**
 * Replace the input extension with .dot for
 * drag-and-drop/file-based use.
 *
 * @param input_name The input file name.
 * @return The output file name.
 */
static char *default_output_name(const char *input_name) {
    const char *slash = strrchr(input_name, '/');
    const char *dot = strrchr(input_name, '.');
    if (!dot || (slash && dot < slash) || dot == input_name)
        dot = input_name + strlen(input_name);
    size_t prefix_length = (size_t) (dot - input_name);
    char *output_name = malloc(prefix_length + 5);
    if (!output_name) die("out of memory");
    memcpy(output_name, input_name, prefix_length);
    strcpy(output_name + prefix_length, ".dot");
    return output_name;
}

/**
 * Print the command-line synopsis and the stdin/stdout defaults.
 *
 * @param out The output stream.
 * @param name The program name.
 */
static void usage(FILE *out, const char *name) {
    fprintf(
        out,
        "Usage: %s [ -h || --help ] [-o OUTPUT] [INPUT]\n\n",
        name);
    fputs("Convert numbered, line-based BASIC into a "
          "Graphviz directed graph"
          ".\n\n", out);
    fputs(
        "Arguments:\n"
        "  INPUT           input file (defaults to stdin)\n\n", out);
    fputs("Options:\n"
          "  -h, --help   print this message and exit\n"
          "-o OUTPUT    output file (defaults to stdout)\n"
          "Help supersedes any other option.\n", out);
}

int main(int argc, char **argv) {
    const char *input_name = NULL;
    const char *output_name = NULL;

    for (int i = 1; i < argc; ++i) {
        const char *arg = argv[i];

        if (strcmp(arg, "-h") == 0 || strcmp(arg, "--help") == 0) {
            usage(stdout, argv[0]);
            return EXIT_SUCCESS;
        }

        if (strcmp(arg, "-o") == 0) {
            if (i + 1 >= argc) {
                fprintf(
                    stderr,
                    "%s: option -o requires an argument.\n",
                    argv[0]);
                return EXIT_FAILURE;
            }
            output_name = argv[++i];
            continue;
        }

        if (arg[0] == '-' && arg[1] != '\0') {
            fprintf(stderr, "%s: unknown option: '%s'\n", argv[0], arg);
            usage(stderr, argv[0]);
            return EXIT_FAILURE;
        }

        if (!input_name) {
            input_name = arg;
        } else {
            fprintf(stderr, "%s: too many input files\n", argv[0]);
            usage(stderr, argv[0]);
            return EXIT_FAILURE;
        }
    }

    /* A filename is optional: no filename means that BASIC is read from stdin. */
    FILE *input = input_name ? fopen(input_name, "r") : stdin;
    if (!input) {
        perror(input_name);
        return EXIT_FAILURE;
    }
    Program program = {0};
    char buffer[4096];
    unsigned long physical_line = 0;
    /* Read and normalize each physical source line before parsing it. */
    while (fgets(buffer, sizeof(buffer), input)) {
        ++physical_line;
        const char *p = buffer;
        while (isspace((unsigned char)*p)) ++p;
        if (!*p) continue;
        long number;
        const char *after_number = read_number(p, &number);
        if (!after_number) {
            fprintf(stderr, "basic-digraph: invalid BASIC line %lu\n",
                    physical_line);
            return EXIT_FAILURE;
        }
        while (isspace((unsigned char)*after_number)) ++after_number;
        char *end = (char *) after_number + strlen(after_number);
        while (end > after_number && isspace((unsigned char)end[-1])) --end;
        *end = '\0';
        add_line(&program, number, after_number);
    }
    if (ferror(input)) {
        perror(input_name ? input_name : "stdin");
        return EXIT_FAILURE;
    }
    if (input_name) fclose(input);

    /* Parsing is separate from output so the graph can be written to any stream. */
    EdgeList edges = {0};
    parse_edges(&program, &edges);
    char *generated_output_name = NULL;
    /* With a file input, default to a neighboring .dot file; stdin stays stdout. */
    if (!output_name && input_name) {
        generated_output_name = default_output_name(input_name);
        output_name = generated_output_name;
    }
    FILE *output = output_name ? fopen(output_name, "w") : stdout;
    if (!output) {
        perror(output_name);
        return EXIT_FAILURE;
    }
    write_dot(output, &program, &edges);
    if (output_name) fclose(output);
    free(generated_output_name);
    for (size_t i = 0; i < program.count; ++i) free(program.items[i].text);
    free(program.items);
    for (size_t i = 0; i < edges.count; ++i) free(edges.items[i].label);
    free(edges.items);
    return EXIT_SUCCESS;
}
