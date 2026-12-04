# ocsh — Mini-shell en C (Projet Semestriel — Sujet 3)

**Module :** Systèmes d'Exploitation (Pr. Ilias Tougui — UIR / ESIN)  
**Équipe :** Lina, Jannat, Amira, Meriem  

`ocsh` est un interpréteur de commandes (mini-shell) écrit en langage C sous Linux qui appelle directement les appels système du noyau (`fork`, `execvp`, `waitpid`, `pipe`, `dup2`, `open`, `chdir`, `sigaction`, `setpgid`) afin de reproduire les mécanismes fondamentaux d'un shell type Bash avec des commandes renommées (builtins et alias) et l'opérateur de pipe `->`.

## 1. Structure du dépôt

.
├── code/
│   ├── Makefile
│   └── ocsh.c          # Code source C commenté
├── README.md           # Description du projet et instructions d'exécution
├── report.pdf          # Rapport de 2 à 4 pages (approche, difficultés, résultats, liens avec le cours)
└── demo.mp4            # Vidéo de démonstration (caméra ouverte) présentant le travail et le code

## 2. Architecture et fonctionnalités implémentées

1. **Boucle REPL (`main`, `read_line`, `execute_line`)** : affiche le prompt `ocsh> `, lit la ligne saisie par l'utilisateur, effectue l'expansion des variables et substitutions, découpe le pipeline sur `->`, analyse chaque commande (`parse_cmd`) puis exécute les processus.
2. **Commandes internes (Builtins)** : exécutées directement dans le processus parent lorsqu'elles sont lancées seules (sans `pipe` ni arrière-plan `&`), ce qui est indispensable pour modifier l'état réel du shell (`go`, `quit`, `export`) :
   * `go [dir]` : équivalent de `cd [dir]` via `chdir()` (utilise `$HOME` si aucun dossier n'est précisé).
   * `quit [code]` : équivalent de `exit [code]` pour quitter proprement le shell.
   * `path` : équivalent de `pwd` via `getcwd()`.
   * `say [-n] ...` : équivalent de `echo [-n] ...`.
   * `info` : équivalent de `help` (affiche l'aide des commandes et de la syntaxe).
   * `past` : équivalent de `history` (affiche l'historique des commandes de la session).
   * `osinfo` : affiche les informations du module (`Systèmes d'Exploitation -- UIR/ESIN` dans le code actuel ; à aligner sur `Systèmes d'Exploitation UIR/ESIN` de l'énoncé).
   * `export VAR=val` (ainsi que l'affectation `VAR=val`) : définit et exporte les variables d'environnement via `setenv()`.
3. **Alias de commandes externes (`resolve_alias`)** : traduits automatiquement avant l'appel à `execvp()` :
   * `list` -> `ls`
   * `show` -> `cat`
   * `copy` -> `cp`
   * `move` -> `mv`
   * `del` -> `rm`
   * `newdir` -> `mkdir`
   * `newfile` -> `touch`
4. **Pipes (`->`) et redirections (`<`, `>`, `>>`)** :
   * `split_pipeline` découpe la ligne sur `->` (en respectant les guillemets `'...'` et `"..."`) et `run_pipeline` relie les commandes via `pipe()` et `dup2()`, en fermant les descripteurs inutilisés pour éviter tout blocage.
   * `apply_redirs` gère `<` (`O_RDONLY` vers `STDIN_FILENO`), `>` (`O_WRONLY | O_CREAT | O_TRUNC` vers `STDOUT_FILENO`) et `>>` (`O_WRONLY | O_CREAT | O_APPEND` vers `STDOUT_FILENO`) via `dup2()`.
5. **Arrière-plan (`&`) et signaux (`SIGINT`, `SIGCHLD`, `SIGQUIT`, `SIGTSTP`)** :
   * L'opérateur `&` en fin de commande lance le processus en arrière-plan sans bloquer le prompt, isole son groupe de processus (`setpgid(0, 0)`) afin qu'un `Ctrl+C` (`SIGINT`) ne le tue pas à tort, enregistre son PID dans `$!` et affiche `[bg] <pid>`.
   * Le gestionnaire `on_sigchld` appelle `waitpid(-1, NULL, WNOHANG)` pour récolter les processus fils terminés et éviter les processus zombies, tandis que `report_done()` notifie leur fin (`[ocsh] processus <pid> termine`).
6. **Variables, substitutions, configuration et mode script** :
   * Expansion de `$VAR`, `${VAR}`, `$?` (code de retour de la dernière commande) et `$!` (PID du dernier processus en arrière-plan), sans expansion à l'intérieur des apostrophes `'...'`.
   * Substitution de commande via `$(...)` et `` `...` `` grâce à `capture()` (`pipe` + `fork` + `dup2`).
   * Chargement automatique de `~/.ocshrc` au démarrage s'il existe, et exécution de fichiers scripts via `./ocsh script.ocsh`.

## 3. Compilation et exécution

### Prérequis
* Environnement Linux avec un compilateur C (`gcc`) et `make`.
* Optionnel : bibliothèque `readline` (`libreadline-dev`) pour compiler avec `-DUSE_READLINE`.

### Compilation avec `Makefile` ou `gcc`

Placez-vous dans le dossier `code/` :

cd code
make

Ou compilez directement avec `gcc` :

gcc -Wall -Wextra -std=c11 -D_GNU_SOURCE -o ocsh ocsh.c

Pour compiler avec `readline` (historique et auto-complétion) :

gcc -Wall -Wextra -std=c11 -D_GNU_SOURCE -DUSE_READLINE -o ocsh ocsh.c -lreadline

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
ocsh> path
ocsh> say hello > f.txt
ocsh> show f.txt
ocsh> show f.txt -> wc -l
ocsh> sleep 10 &
ocsh> ps
ocsh> osinfo
ocsh> quit

## 5. Concepts du cours mobilisés

* **Programme vs processus** : distinction entre le fichier exécutable sur disque et l'instance active en mémoire (PID, espace d'adressage, table des descripteurs).
* **Appels système `fork()` / `execvp()` / `waitpid()`** : création de processus fils, remplacement de l'image mémoire par `execvp()`, et récupération du statut de sortie.
* **Processus zombies et orphelins** : prévention des zombies via la récolte asynchrone dans le gestionnaire `SIGCHLD` (`waitpid(-1, NULL, WNOHANG)`).
* **Builtins non forkables** : exécution de `go` (`chdir`), `quit` (`exit`) et `export` (`setenv`) directement dans le shell parent.
* **IPC et descripteurs de fichiers (`0`, `1`, `2`)** : redirections via `dup2()` et communication inter-processus unidirectionnelle via `pipe()`.
* **Signaux et frontière mode utilisateur / mode noyau** : interception de `SIGINT`/`SIGCHLD` via `sigaction` et transition vers le mode noyau lors des appels système.
