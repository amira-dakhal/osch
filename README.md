# ocsh — Mini-shell en C (Projet Semestriel — Sujet 3)

**Module :** Systèmes d'Exploitation (Pr. Ilias Tougui — UIR / ESIN)  
**Équipe :** Lina, Jannat, Amira, Meriem  

`ocsh` est un interpréteur de commandes (mini-shell) écrit en langage C sous Linux qui appelle directement les appels système du noyau (`fork`, `execvp`, `waitpid`, `pipe`, `dup2`, `open`, `chdir`, `signal`, `tcsetattr`) afin de reproduire les mécanismes fondamentaux d'un shell type Bash avec des commandes renommées (builtins et alias) et l'opérateur de pipe `->`.

## 1. Structure du dépôt

.
├── code/
│   ├── Makefile
│   └── ocsh.c          # Code source C commenté
├── README.md           # Description du projet et instructions d'exécution
├── report.pdf          # Rapport de 2 à 4 pages (approche, difficultés, résultats, liens avec le cours)
└── demo.mp4            # Vidéo de démonstration (caméra ouverte) présentant le travail et le code

## 2. Architecture et fonctionnalités implémentées

1. **Boucle REPL (`main`, `print_prompt`, `read_interactive`, `execute_line`)** : affiche le prompt dynamique `ocsh:<répertoire_courant>> ` (ou `ocsh> `), lit la ligne saisie caractère par caractère en mode brut (`termios`) avec gestion du retour arrière, `Ctrl+D` et auto-complétion des fichiers via la touche `Tab` (`complete_filename`), effectue la substitution de commandes et l'expansion des variables, découpe le pipeline sur `->`, analyse les arguments (`tokenize`) puis exécute les processus.
2. **Commandes internes (Builtins)** : exécutées directement dans le processus parent lorsqu'elles sont lancées seules (sans `pipe` ni arrière-plan `&`) afin de modifier l'état réel du shell (`go`/`cd`, `quit`/`exit`, `export`) :
   * `go [dossier]` (ou `cd [dossier]`) : change le répertoire courant via `chdir()` (utilise `$HOME` si aucun dossier n'est précisé).
   * `quit` (ou `exit`) : quitte proprement la boucle du shell.
   * `pwd` : affiche le répertoire de travail courant via `getcwd()`.
   * `say ...` (ou `echo ...`) : affiche ses arguments sur la sortie standard.
   * `help` : affiche l'aide des commandes, alias et opérateurs disponibles.
   * `history` : affiche l'historique des commandes de la session (jusqu'à 100 entrées).
   * `path` : affiche la valeur de la variable d'environnement `PATH`.
   * `info` : affiche les informations du module (`Systemes d'Exploitation -- UIR/ESIN`).
   * `export [NOM=valeur]` : définit et exporte une variable d'environnement via `setenv()`, ou affiche toutes les variables d'environnement (`environ`) si aucun argument n'est fourni.
3. **Alias de commandes externes (`apply_alias`)** : traduits automatiquement avant l'appel à `execvp()` :
   * `list` -> `ls`
   * `show` -> `cat`
   * `copy` -> `cp`
   * `move` -> `mv`
   * `del` -> `rm`
   * `newdir` -> `mkdir`
   * `newfile` -> `touch`
4. **Pipes (`->`) et redirections (`<`, `>`, `>>`)** :
   * `execute_line` découpe la ligne sur l'opérateur `->` et relie les étapes via `pipe()` et `dup2()`, en fermant les descripteurs inutilisés dans le parent et les fils pour éviter tout blocage.
   * `apply_redirections` gère `<` (`O_RDONLY` vers `STDIN_FILENO`), `>` (`O_WRONLY | O_CREAT | O_TRUNC` vers `STDOUT_FILENO`) et `>>` (`O_WRONLY | O_CREAT | O_APPEND` vers `STDOUT_FILENO`) via `dup2()` (les opérateurs doivent être séparés par des espaces).
5. **Arrière-plan (`&`) et gestion de `SIGINT`** :
   * L'opérateur `&` en fin de commande lance le processus en arrière-plan sans bloquer le prompt, affiche `[<pid>] lance en arriere-plan` et enregistre le PID dans `$!`.
   * Le gestionnaire `handle_sigint` intercepte `SIGINT` (`Ctrl+C`) afin que le shell parent ne s'interrompe pas au prompt, tandis que `waitpid(-1, NULL, WNOHANG)` récolte les processus fils terminés en début de boucle pour éviter les zombies.
6. **Variables, substitutions, configuration et mode script (`run_script_file`)** :
   * Expansion de `$VAR`, `${VAR}`, `$?` (code de retour de la dernière commande) et `$!` (PID du dernier processus en arrière-plan) via `expand_variables`.
   * Substitution de commande via `$(commande)` et `` `commande` `` grâce à `command_substitute` (`popen`).
   * Chargement automatique de `~/.ocshrc` au démarrage du shell interactif (`load_startup_file`).
   * Exécution de fichiers scripts via `./ocsh script.ocsh` avec prise en charge des commentaires (`#`) et des structures de contrôle imbriquées `if ... then ... else ... fi`, `for VAR in ... do ... done` et `while ... do ... done` (`run_script_range`).

## 3. Compilation et exécution

### Prérequis
* Environnement Linux avec un compilateur C (`gcc`) et `make`.

### Compilation avec `Makefile` ou `gcc`

Placez-vous dans le dossier `code/` :

cd code
make

Ou compilez directement avec `gcc` :

gcc -Wall -Wextra -std=c11 -D_POSIX_C_SOURCE=200809L -o ocsh ocsh.c

Pour nettoyer les fichiers compilés :

make clean

### Lancement de `ocsh`

* **Mode interactif (REPL)** :
./ocsh

* **Mode script** :
./ocsh script.ocsh

## 4. Scénario de démonstration

ocsh> list
ocsh> go ..
ocsh> pwd
ocsh> say hello > f.txt
ocsh> show f.txt
ocsh> show f.txt -> wc -l
ocsh> sleep 10 &
ocsh> ps
ocsh> info
ocsh> quit

## 5. Concepts du cours mobilisés

* **Programme vs processus** : le programme (`ocsh` ou un binaire externe) est l'exécutable stocké sur disque, tandis que le processus est son instance vivante en mémoire dotée d'un PID unique, de son propre espace d'adressage (pile, tas, segments data/bss/texte), d'un contexte d'exécution et d'une table de descripteurs de fichiers.
* **Cycle de vie d'un processus et appels système `fork()`, `execvp()`, `waitpid()`** : `fork()` duplique le processus courant en créant un fils (en distinguant le retour `0` dans le fils et le PID du fils dans le parent), `execvp()` remplace l'image mémoire du fils par un nouveau programme recherché dans `PATH` tout en conservant le PID et les descripteurs ouverts, et `waitpid()` permet au parent d'attendre la fin d'un fils et de récupérer son code de retour (`WIFEXITED` / `WEXITSTATUS`) ou le signal qui l'a terminé (`WIFSIGNALED` / `WTERMSIG`).
* **Processus zombies et orphelins** : lorsqu'un fils se termine, son entrée reste dans la table des processus jusqu'à ce que le parent lise son statut via `waitpid()`, ce qui crée un processus zombie (`Z`) si le parent ne récolte pas la terminaison ; l'appel non bloquant `waitpid(-1, NULL, WNOHANG)` dans la boucle principale permet de nettoyer les fils achevés sans bloquer le prompt. À l'inverse, si un parent meurt avant son fils, le fils devient orphelin et est rattaché à un processus ancêtre (comme `init`/`systemd`) qui assure sa prise en charge.
* **Builtins non forkables et état du processus** : certaines commandes ne peuvent pas être exécutées dans un processus fils via `execvp()` car les modifications d'état d'un fils sont perdues à sa mort ou limitées à son propre espace : `go`/`cd` appelle `chdir()` pour modifier le répertoire courant du shell parent, `quit`/`exit` arrête la boucle du shell parent, et `export` appelle `setenv()` pour modifier l'environnement du processus parent.
* **IPC, descripteurs de fichiers (`0`, `1`, `2`) et redirections** : chaque processus dispose par convention des descripteurs `STDIN_FILENO` (`0`), `STDOUT_FILENO` (`1`) et `STDERR_FILENO` (`2`) ; `open()` ouvre un fichier et retourne un descripteur, `dup2(ancien_fd, nouveau_fd)` redirige l'entrée ou la sortie standard vers ce fichier ou vers l'extrémité d'un `pipe(fd)` (canal mémoire unidirectionnel reliant `fd[1]` en écriture à `fd[0]` en lecture), et la fermeture rigoureuse des descripteurs inutilisés évite les interblocages (`EOF` non reçu sur un pipe).
* **Signaux, gestion du terminal (`termios`) et frontière mode utilisateur / mode noyau** : les signaux (comme `SIGINT` envoyé par `Ctrl+C`) sont des notifications asynchrones transmises par le noyau à un processus ; `signal(SIGINT, handle_sigint)` permet au shell d'intercepter `SIGINT` pour afficher un retour à la ligne sans quitter, tandis que `tcgetattr()` / `tcsetattr()` configurent le terminal en mode canonique ou brut (`ICANON`, `ECHO`) pour gérer la saisie caractère par caractère et la touche `Tab`. Chaque appel système (`fork`, `pipe`, `dup2`, `open`, `chdir`, `waitpid`, `tcsetattr`) provoque une transition contrôlée du **mode utilisateur** (espace protégé du programme) vers le **mode noyau** (exécution privilégiée par l'OS sur le matériel).

   
