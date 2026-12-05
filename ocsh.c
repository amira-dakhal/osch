/*
 * ocsh - Mini-shell en C
 * Projet 3 : Systèmes d'exploitation
 *
 * Fonctionnalités de cette version :
 * - boucle interactive (REPL)
 * - exécution des commandes externes avec fork/execvp/waitpid
 * - builtins : go, quit, pwd, say, help, history, path, info, export
 * - alias demandés dans le sujet : list, show, copy, move, del,
 *   newdir et newfile
 * - redirections : <, > et >>
 * - pipes : opérateur -> (exemple : show fichier.txt -> wc -l)
 * - arrière-plan avec &
 *
 * Limites pédagogiques :
 * - le parseur gère les guillemets simples/doubles, mais ce n'est pas
 *   un parseur Bash complet ;
 * - pas encore de job control complet (jobs/fg/bg), de substitution
 *   $(...), de fichier .ocshrc ni de langage de script if/for/while.
 */

#define _POSIX_C_SOURCE 200809L

#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <dirent.h>
#include <termios.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

#define MAX_LINE 4096
#define MAX_ARGS 128
#define HISTORY_SIZE 100
#define MAX_STAGES 16

static char *history[HISTORY_SIZE];
static int history_count = 0;
static int last_status = 0;
static pid_t last_background_pid = -1;
static int shell_running = 1;

/* ---------- Outils généraux ---------- */

static void add_history(const char *line) {
    if (!line || !*line) return;
    if (history_count == HISTORY_SIZE) {
        free(history[0]);
        memmove(history, history + 1, sizeof(char *) * (HISTORY_SIZE - 1));
        history_count--;
    }
    history[history_count++] = strdup(line);
}

static void print_prompt(void) {
    char cwd[1024];
    if (getcwd(cwd, sizeof(cwd)))
        printf("ocsh:%s> ", cwd);
    else
        printf("ocsh> ");
    fflush(stdout);
}


static int execute_line(char *line);

/* Exécute le contenu d'une substitution de commande et récupère sa sortie.
 * Les formes $(commande) et `commande` sont reconnues.
 */
static char *command_substitute(const char *input) {
    size_t cap = strlen(input) * 4 + 128, out = 0;
    char *result = malloc(cap);
    if (!result) return NULL;

    for (size_t i = 0; input[i];) {
        size_t consumed = 0;

        if (input[i] == '$' && input[i + 1] == '(') {
            size_t j = i + 2;
            int depth = 1;
            while (input[j] && depth) {
                if (input[j] == '(') depth++;
                else if (input[j] == ')') depth--;
                j++;
            }
            if (depth == 0) {
                size_t n = j - (i + 2) - 1;
                char *tmp = strndup(input + i + 2, n);
                if (!tmp) { free(result); return NULL; }
                FILE *fp = popen(tmp, "r");
                free(tmp);
                if (fp) {
                    char chunk[256];
                    while (fgets(chunk, sizeof(chunk), fp)) {
                        size_t k = strlen(chunk);
                        while (out + k + 2 > cap) {
                            cap *= 2; result = realloc(result, cap);
                            if (!result) { pclose(fp); return NULL; }
                        }
                        memcpy(result + out, chunk, k); out += k;
                    }
                    pclose(fp);
                }
                consumed = j - i;
            }
        } else if (input[i] == '`') {
            size_t j = i + 1;
            while (input[j] && input[j] != '`') j++;
            if (input[j] == '`') {
                char *tmp = strndup(input + i + 1, j - i - 1);
                if (!tmp) { free(result); return NULL; }
                FILE *fp = popen(tmp, "r");
                free(tmp);
                if (fp) {
                    char chunk[256];
                    while (fgets(chunk, sizeof(chunk), fp)) {
                        size_t k = strlen(chunk);
                        while (out + k + 2 > cap) {
                            cap *= 2; result = realloc(result, cap);
                            if (!result) { pclose(fp); return NULL; }
                        }
                        memcpy(result + out, chunk, k); out += k;
                    }
                    pclose(fp);
                }
                consumed = j - i + 1;
            }
        }

        if (consumed) {
            i += consumed;
        } else {
            if (out + 2 > cap) {
                cap *= 2; result = realloc(result, cap);
                if (!result) return NULL;
            }
            result[out++] = input[i++];
        }
    }
    /* Les retours à la ligne terminaux sont supprimés, comme dans un shell. */
    while (out && result[out - 1] == '\n') out--;
    result[out] = '\0';
    return result;
}

/* Complétion simple des noms de fichiers dans le répertoire courant.
 * Le terminal reste en mode canonique : la touche Tab complète après Entrée
 * n'est donc pas interceptée ici. La fonction est utilisée par le lecteur
 * interactif ci-dessous lorsqu'il reçoit un caractère Tab en mode brut.
 */
static void complete_filename(char *line, size_t *length, size_t capacity) {
    size_t start = *length;
    while (start > 0 && !isspace((unsigned char)line[start - 1])) start--;
    const char *prefix = line + start;
    size_t plen = *length - start;
    DIR *dir = opendir(".");
    if (!dir) return;

    char *matches[128];
    int count = 0;
    struct dirent *entry;
    while ((entry = readdir(dir)) != NULL && count < 128) {
        if (!strncmp(entry->d_name, prefix, plen))
            matches[count++] = strdup(entry->d_name);
    }
    closedir(dir);

    if (count == 1) {
        size_t mlen = strlen(matches[0]);
        if (*length + mlen - plen + 1 < capacity) {
            memcpy(line + *length, matches[0] + plen, mlen - plen);
            *length += mlen - plen;
            line[*length] = '\0';
            putchar('\r');
            printf("ocsh> %s", line);
            fflush(stdout);
        }
    } else if (count > 1) {
        putchar('\n');
        for (int i = 0; i < count; i++) {
            printf("%s  ", matches[i]);
        }
        putchar('\n');
        printf("ocsh> %s", line);
        fflush(stdout);
    }
    for (int i = 0; i < count; i++) free(matches[i]);
}

/* Lecture interactive caractère par caractère pour gérer Tab et Retour arrière. */
static ssize_t read_interactive(char *buffer, size_t capacity) {
    if (!isatty(STDIN_FILENO)) {
        if (!fgets(buffer, (int)capacity, stdin)) return -1;
        return (ssize_t)strlen(buffer);
    }

    struct termios oldt, raw;
    if (tcgetattr(STDIN_FILENO, &oldt) != 0) return -1;
    raw = oldt;
    raw.c_lflag &= (tcflag_t) ~(ICANON | ECHO);
    raw.c_cc[VMIN] = 1;
    raw.c_cc[VTIME] = 0;
    if (tcsetattr(STDIN_FILENO, TCSAFLUSH, &raw) != 0) return -1;

    size_t len = 0;
    while (len + 1 < capacity) {
        char c;
        ssize_t n = read(STDIN_FILENO, &c, 1);
        if (n <= 0) break;
        if (c == '\n' || c == '\r') {
            putchar('\n');
            break;
        } else if (c == 4 && len == 0) { /* Ctrl+D */
            tcsetattr(STDIN_FILENO, TCSAFLUSH, &oldt);
            return -1;
        } else if (c == 127 || c == '\b') {
            if (len) {
                len--; buffer[len] = '\0';
                write(STDOUT_FILENO, "\b \b", 3);
            }
        } else if (c == '\t') {
            buffer[len] = '\0';
            complete_filename(buffer, &len, capacity);
        } else if (isprint((unsigned char)c) || c == ' ') {
            buffer[len++] = c;
            buffer[len] = '\0';
            write(STDOUT_FILENO, &c, 1);
        }
    }
    buffer[len] = '\0';
    tcsetattr(STDIN_FILENO, TCSAFLUSH, &oldt);
    return (ssize_t)len;
}

/* Exécute les lignes d'un script. Syntaxe prise en charge :
 * if commande / then / ... / else / ... / fi
 * for nom in valeur1 valeur2 / do / ... / done
 * while commande / do / ... / done
 * Les blocs peuvent être imbriqués.
 */
static int run_script_range(char **lines, int begin, int end);

static int find_matching_end(char **lines, int start, int end,
                             const char *open1, const char *open2,
                             const char *close_word, int *else_line) {
    int depth = 0;
    if (else_line) *else_line = -1;
    for (int i = start; i < end; i++) {
        char tmp[MAX_LINE];
        snprintf(tmp, sizeof(tmp), "%s", lines[i]);
        char *s = tmp;
        while (isspace((unsigned char)*s)) s++;
        if (!strncmp(s, open1, strlen(open1)) ||
            (open2 && !strncmp(s, open2, strlen(open2)))) depth++;
        else if (else_line && depth == 1 && !strcmp(s, "else")) *else_line = i;
        else if (!strcmp(s, close_word)) {
            depth--;
            if (depth == 0) return i;
        }
    }
    return -1;
}

static int run_script_range(char **lines, int begin, int end) {
    int status = 0;
    for (int i = begin; i < end; i++) {
        char work[MAX_LINE];
        snprintf(work, sizeof(work), "%s", lines[i]);
        char *s = work;
        while (isspace((unsigned char)*s)) s++;
        size_t slen = strlen(s);
        while (slen && isspace((unsigned char)s[slen - 1])) s[--slen] = '\0';
        if (!*s || *s == '#') continue;

        if (!strncmp(s, "if ", 3)) {
            int else_at = -1;
            int close_at = find_matching_end(lines, i, end, "if ", NULL, "fi", &else_at);
            if (close_at < 0) {
                fprintf(stderr, "ocsh: if sans fi\n"); return 2;
            }
            char *condition = s + 3;
            int cond_status = execute_line(condition);
            int body_start = i + 1;
            if (body_start < close_at && !strcmp(lines[body_start], "then")) body_start++;
            if (cond_status == 0) {
                status = run_script_range(lines, body_start,
                                          else_at >= 0 ? else_at : close_at);
            } else if (else_at >= 0) {
                status = run_script_range(lines, else_at + 1, close_at);
            }
            i = close_at;
        } else if (!strncmp(s, "for ", 4)) {
            int close_at = find_matching_end(lines, i, end, "for ", "while ", "done", NULL);
            if (close_at < 0) { fprintf(stderr, "ocsh: for sans done\n"); return 2; }
            char var[128] = "";
            char values[MAX_LINE] = "";
            if (sscanf(s, "for %127s in %4095[^\n]", var, values) < 2) {
                fprintf(stderr, "ocsh: syntaxe: for VAR in valeurs\n"); return 2;
            }
            char *body_start_ptr = (i + 1 < close_at && !strcmp(lines[i + 1], "do"))
                                   ? lines[i + 2] : lines[i + 1];
            (void)body_start_ptr;
            int body_start = i + 1;
            if (body_start < close_at && !strcmp(lines[body_start], "do")) body_start++;
            char *save = NULL;
            for (char *v = strtok_r(values, " \t", &save); v; v = strtok_r(NULL, " \t", &save)) {
                setenv(var, v, 1);
                status = run_script_range(lines, body_start, close_at);
            }
            i = close_at;
        } else if (!strncmp(s, "while ", 6)) {
            int close_at = find_matching_end(lines, i, end, "for ", "while ", "done", NULL);
            if (close_at < 0) { fprintf(stderr, "ocsh: while sans done\n"); return 2; }
            int body_start = i + 1;
            if (body_start < close_at && !strcmp(lines[body_start], "do")) body_start++;
            int iterations = 0;
            while (iterations++ < 1000 && execute_line(s + 6) == 0)
                status = run_script_range(lines, body_start, close_at);
            if (iterations >= 1000)
                fprintf(stderr, "ocsh: limite de 1000 iterations atteinte\n");
            i = close_at;
        } else if (!strcmp(s, "then") || !strcmp(s, "do") ||
                   !strcmp(s, "else") || !strcmp(s, "fi") ||
                   !strcmp(s, "done")) {
            continue;
        } else {
            status = execute_line(s);
        }
        if (!shell_running) break;
    }
    return status;
}

static int run_script_file(const char *filename) {
    FILE *fp = fopen(filename, "r");
    if (!fp) { perror(filename); return 1; }
    char **lines = NULL;
    size_t count = 0, cap = 0;
    char *line = NULL;
    size_t linecap = 0;
    while (getline(&line, &linecap, fp) >= 0) {
        if (count == cap) {
            cap = cap ? cap * 2 : 32;
            char **tmp = realloc(lines, cap * sizeof(char *));
            if (!tmp) { perror("realloc"); break; }
            lines = tmp;
        }
        line[strcspn(line, "\r\n")] = '\0';
        lines[count++] = strdup(line);
    }
    free(line);
    fclose(fp);
    int status = run_script_range(lines, 0, (int)count);
    for (size_t i = 0; i < count; i++) free(lines[i]);
    free(lines);
    return status;
}

static void load_startup_file(void) {
    const char *home = getenv("HOME");
    char path[1024];
    if (!home) return;
    snprintf(path, sizeof(path), "%s/.ocshrc", home);
    FILE *fp = fopen(path, "r");
    if (!fp) return; /* Le fichier est facultatif. */
    char *line = NULL;
    size_t cap = 0;
    while (getline(&line, &cap, fp) >= 0) {
        line[strcspn(line, "\r\n")] = '\0';
        if (*line) execute_line(line);
    }
    free(line);
    fclose(fp);
}


/* Remplace $VAR, ${VAR}, $?, et $! par leur valeur. */
static char *expand_variables(const char *input) {
    size_t cap = strlen(input) * 4 + 128;
    size_t out = 0;
    char *result = malloc(cap);
    if (!result) return NULL;

    for (size_t i = 0; input[i];) {
        if (input[i] == '$') {
            i++;
            char value[64] = "";
            char name[256] = "";
            size_t n = 0;

            if (input[i] == '?') {
                snprintf(value, sizeof(value), "%d", last_status);
                i++;
            } else if (input[i] == '!') {
                snprintf(value, sizeof(value), "%ld", (long)last_background_pid);
                i++;
            } else {
                int braced = input[i] == '{';
                if (braced) i++;
                while (input[i] && (isalnum((unsigned char)input[i]) ||
                       input[i] == '_') && n < sizeof(name) - 1)
                    name[n++] = input[i++];
                name[n] = '\0';
                if (braced && input[i] == '}') i++;
                const char *env = getenv(name);
                if (env) snprintf(value, sizeof(value), "%s", env);
            }

            size_t vlen = strlen(value);
            while (out + vlen + 2 > cap) {
                cap *= 2;
                result = realloc(result, cap);
                if (!result) return NULL;
            }
            memcpy(result + out, value, vlen);
            out += vlen;
        } else {
            if (out + 2 > cap) {
                cap *= 2;
                result = realloc(result, cap);
                if (!result) return NULL;
            }
            result[out++] = input[i++];
        }
    }
    result[out] = '\0';
    return result;
}

/* Découpe une ligne en mots en respectant les guillemets.
 * Les opérateurs <, > et >> doivent être séparés par des espaces.
 */
static int tokenize(char *line, char **argv) {
    int argc = 0;
    char *p = line;

    while (*p && argc < MAX_ARGS - 1) {
        while (isspace((unsigned char)*p)) p++;
        if (!*p) break;

        char *start = p;
        char quote = 0;
        char *writep = p;

        while (*p) {
            if (quote) {
                if (*p == quote) {
                    quote = 0;
                    p++;
                } else {
                    *writep++ = *p++;
                }
            } else if (*p == '\'' || *p == '"') {
                quote = *p++;
            } else if (isspace((unsigned char)*p)) {
                p++; /* avancer avant d'écrire le terminateur sur l'ancien espace */
                break;
            } else {
                *writep++ = *p++;
            }
        }
        *writep = '\0';
        argv[argc++] = start;
        while (isspace((unsigned char)*p)) p++;
    }
    argv[argc] = NULL;
    return argc;
}

/* ---------- Builtins ---------- */

static int is_parent_builtin(const char *cmd) {
    return cmd && (!strcmp(cmd, "go") || !strcmp(cmd, "cd") || !strcmp(cmd, "osinfo") ||
                   !strcmp(cmd, "quit") || !strcmp(cmd, "exit") ||
                   !strcmp(cmd, "export")|| !strcmp(cmd, "osinfo"));
}

static int run_builtin(char **argv) {
    if (!argv[0]) return 0;
if (!strcmp(argv[0], "osinfo")) {
    puts("Systèmes d'Exploitation -- UIR/ESIN");
    return 0;
}
    if (!strcmp(argv[0], "go") || !strcmp(argv[0], "cd")) {
        const char *dest = argv[1] ? argv[1] : getenv("HOME");
        if (!dest) dest = "/";
        if (chdir(dest) != 0) {
            perror("ocsh: go");
            return 1;
        }
        return 0;
    }

    if (!strcmp(argv[0], "quit") || !strcmp(argv[0], "exit")) {
        shell_running = 0;
        return 0;
    }

    if (!strcmp(argv[0], "pwd")) {
        char cwd[1024];
        if (getcwd(cwd, sizeof(cwd))) puts(cwd);
        else perror("ocsh: pwd");
        return 0;
    }

    if (!strcmp(argv[0], "say") || !strcmp(argv[0], "echo")) {
        for (int i = 1; argv[i]; i++) {
            if (i > 1) putchar(' ');
            fputs(argv[i], stdout);
        }
        putchar('\n');
        return 0;
    }

    if (!strcmp(argv[0], "help")) {
        puts("Builtins : go [dossier], quit, pwd, say, help, history, path, info, export");
        puts("Alias    : list=ls, show=cat, copy=cp, move=mv, del=rm");
        puts("           newdir=mkdir, newfile=touch");
        puts("Redirections : commande < fichier, commande > fichier, commande >> fichier");
        puts("Pipe : commande1 -> commande2       Arriere-plan : commande &");
        return 0;
    }

    if (!strcmp(argv[0], "history")) {
        for (int i = 0; i < history_count; i++)
            printf("%d  %s\n", i + 1, history[i]);
        return 0;
    }

    if (!strcmp(argv[0], "path")) {
        const char *p = getenv("PATH");
        puts(p ? p : "");
        return 0;
    }

    if (!strcmp(argv[0], "info")) {
        puts("Systemes d'Exploitation -- UIR/ESIN");
        return 0;
    }

    if (!strcmp(argv[0], "export")) {
        if (!argv[1]) {
            extern char **environ;
            for (char **e = environ; *e; e++) puts(*e);
            return 0;
        }
        char *eq = strchr(argv[1], '=');
        if (!eq) {
            fprintf(stderr, "ocsh: export: utiliser NOM=valeur\n");
            return 1;
        }
        *eq = '\0';
        if (setenv(argv[1], eq + 1, 1) != 0) perror("ocsh: export");
        return 0;
    }

    return -1; /* Ce n'est pas un builtin. */
}

/* Convertit les noms d'alias du sujet vers les commandes Unix. */
static void apply_alias(char **argv) {
    if (!argv[0]) return;
    const char *replacement = NULL;
    if (!strcmp(argv[0], "list")) replacement = "ls";
    else if (!strcmp(argv[0], "show")) replacement = "cat";
    else if (!strcmp(argv[0], "copy")) replacement = "cp";
    else if (!strcmp(argv[0], "move")) replacement = "mv";
    else if (!strcmp(argv[0], "del")) replacement = "rm";
    else if (!strcmp(argv[0], "newdir")) replacement = "mkdir";
    else if (!strcmp(argv[0], "newfile")) replacement = "touch";

    if (replacement) argv[0] = (char *)replacement;
}

/* ---------- Redirections et exécution ---------- */

static int apply_redirections(char **argv) {
    int in_fd = -1, out_fd = -1;
    int j = 0;

    for (int i = 0; argv[i]; i++) {
        if (!strcmp(argv[i], "<") || !strcmp(argv[i], ">") ||
            !strcmp(argv[i], ">>")) {
            char op[3];
            snprintf(op, sizeof(op), "%s", argv[i]);
            if (!argv[i + 1]) {
                fprintf(stderr, "ocsh: fichier manquant apres %s\n", op);
                return -1;
            }
            const char *filename = argv[++i];
            if (!strcmp(op, "<")) {
                in_fd = open(filename, O_RDONLY);
                if (in_fd < 0) { perror(filename); return -1; }
            } else {
                int flags = O_WRONLY | O_CREAT |
                            (!strcmp(op, ">>") ? O_APPEND : O_TRUNC);
                out_fd = open(filename, flags, 0644);
                if (out_fd < 0) { perror(filename); return -1; }
            }
        } else {
            argv[j++] = argv[i];
        }
    }
    argv[j] = NULL;

    if (in_fd >= 0) {
        if (dup2(in_fd, STDIN_FILENO) < 0) perror("dup2");
        close(in_fd);
    }
    if (out_fd >= 0) {
        if (dup2(out_fd, STDOUT_FILENO) < 0) perror("dup2");
        close(out_fd);
    }
    return 0;
}

static void execute_stage(char **argv) {
    if (!argv[0]) _exit(0);

    /* Dans un processus fils, les builtins simples peuvent aussi être lancés. */
    int b = run_builtin(argv);
    if (b >= 0) {
        fflush(stdout);
        fflush(stderr);
        _exit(b);
    }

    apply_alias(argv);
    execvp(argv[0], argv);
    fprintf(stderr, "ocsh: %s: commande introuvable\n", argv[0]);
    _exit(127);
}

static int execute_line(char *line) {
    char *substituted = command_substitute(line);
    if (!substituted) return 1;
    char *expanded = expand_variables(substituted);
    free(substituted);
    if (!expanded) {
        fprintf(stderr, "ocsh: memoire insuffisante\n");
        return 1;
    }

    /* Détecte le mode arrière-plan : un & final. */
    size_t len = strlen(expanded);
    while (len && isspace((unsigned char)expanded[len - 1])) expanded[--len] = '\0';
    int background = (len && expanded[len - 1] == '&');
    if (background) expanded[--len] = '\0';

    /* Sépare les étapes d'un pipeline avec l'opérateur ->. */
    char *stages[MAX_STAGES];
    int count = 0;
    /* Le séparateur de pipe est exactement "->". */
    char *cursor = expanded;
    while (cursor && count < MAX_STAGES) {
        char *arrow = strstr(cursor, "->");
        if (arrow) {
            *arrow = '\0';
            stages[count++] = cursor;
            cursor = arrow + 2;
        } else {
            stages[count++] = cursor;
            break;
        }
    }
    if (count == 0) { free(expanded); return 0; }

    char *args[MAX_STAGES][MAX_ARGS];
    int argc[MAX_STAGES];
    for (int s = 0; s < count; s++) {
        argc[s] = tokenize(stages[s], args[s]);
        if (argc[s] == 0) { free(expanded); return 0; }
    }

    /* Un builtin qui modifie le shell doit s'exécuter dans le parent. */
    if (count == 1 && !background && is_parent_builtin(args[0][0])) {
        int status = run_builtin(args[0]);
        free(expanded);
        return status < 0 ? 0 : status;
    }

    int pipes[MAX_STAGES - 1][2];
    for (int i = 0; i < count - 1; i++) {
        if (pipe(pipes[i]) < 0) {
            perror("ocsh: pipe");
            free(expanded);
            return 1;
        }
    }

    pid_t pids[MAX_STAGES];
    for (int i = 0; i < count; i++) {
        pids[i] = fork();
        if (pids[i] < 0) {
            perror("ocsh: fork");
            free(expanded);
            return 1;
        }
        if (pids[i] == 0) {
            /* Branche les entrées/sorties du pipeline. */
            if (i > 0) dup2(pipes[i - 1][0], STDIN_FILENO);
            if (i < count - 1) dup2(pipes[i][1], STDOUT_FILENO);
            for (int k = 0; k < count - 1; k++) {
                close(pipes[k][0]);
                close(pipes[k][1]);
            }
            if (apply_redirections(args[i]) < 0) _exit(1);
            execute_stage(args[i]);
        }
    }

    for (int i = 0; i < count - 1; i++) {
        close(pipes[i][0]);
        close(pipes[i][1]);
    }

    if (background) {
        last_background_pid = pids[count - 1];
        printf("[%ld] lance en arriere-plan\n", (long)last_background_pid);
        free(expanded);
        return 0;
    }

    int status = 0;
    for (int i = 0; i < count; i++) {
        int wstatus;
        if (waitpid(pids[i], &wstatus, 0) > 0) {
            if (i == count - 1) {
                if (WIFEXITED(wstatus)) status = WEXITSTATUS(wstatus);
                else if (WIFSIGNALED(wstatus)) status = 128 + WTERMSIG(wstatus);
            }
        }
    }
    free(expanded);
    return status;
}

/* Le shell ne doit pas s'arrêter lorsqu'on appuie sur Ctrl+C au prompt. */
static void handle_sigint(int sig) {
    (void)sig;
    write(STDOUT_FILENO, "\n", 1);
}

int main(int argc, char **argv) {
    signal(SIGINT, handle_sigint);

    /* Le fichier ~/.ocshrc est chargé au démarrage du shell interactif. */
    if (argc == 1) load_startup_file();

    /* Un argument signifie : exécuter le fichier comme script ocsh. */
    if (argc >= 2) {
        int result = run_script_file(argv[1]);
        for (int i = 0; i < history_count; i++) free(history[i]);
        return result;
    }

    while (shell_running) {
        while (waitpid(-1, NULL, WNOHANG) > 0) { /* récupération des processus terminés */ }
        print_prompt();
        char input[MAX_LINE];
        ssize_t n = read_interactive(input, sizeof(input));
        if (n < 0) break;

        while (n > 0 && (input[n - 1] == '\n' || input[n - 1] == '\r'))
            input[--n] = '\0';
        if (!*input) continue;

        add_history(input);
        last_status = execute_line(input);
    }

    for (int i = 0; i < history_count; i++) free(history[i]);
    puts("Au revoir !");
    return 0;
}

