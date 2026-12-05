# ocsh — Mini-shell en C (Projet Semestriel — Sujet 3)

**Module :** Systèmes d'Exploitation (Pr. Ilias Tougui — UIR / ESIN)  
**Équipe :** Lina, Jannat, Amira, Meriem  

`ocsh` est un interpréteur de commandes (mini-shell) écrit en langage C sous Linux qui appelle directement les appels système du noyau (`fork`, `execvp`, `waitpid`, `pipe`, `dup2`, `open`, `chdir`, `signal`, `tcsetattr`) afin de reproduire les mécanismes fondamentaux d'un shell type Bash avec des commandes renommées (builtins et alias) et l'opérateur de pipe `->`.

## 1. Structure du dépôt

```text
.
├── code/
│   ├── Makefile
│   └── ocsh.c          # Code source C commenté
├── README.md           # Description du projet et instructions d'exécution
├── report.pdf          # Rapport de 2 à 4 pages (approche, difficultés, résultats, liens avec le cours)
└── demo.mp4            # Vidéo de démonstration (caméra ouverte) présentant le travail et le code
```

## 2. Architecture et fonctionnalités implémentées

1. **Boucle REPL (`main`, `print_prompt`, `read_interactive`, `execute_line`)** : affiche le prompt `ocsh:<répertoire_courant>> ` (ou `ocsh> `), lit la ligne saisie caractère par caractère en mode brut (`termios`) avec gestion du retour arrière, `Ctrl+D` et auto-complétion des fichiers via la touche `Tab` (`complete_filename`), effectue la substitution de commandes et l'expansion des variables, découpe le pipeline sur `->`, analyse les arguments (`tokenize`) puis exécute les processus.
2. **Commandes internes (Builtins)** : exécutées directement dans le processus parent lorsqu'elles sont lancées seules (sans `pipe` ni arrière-plan `&`) afin de modifier l'état réel du shell (`go`/`cd`, `quit`/`exit`, `export`) :
  - `go [dossier]` (ou `cd [dossier]`) : change le répertoire courant via `chdir()` (utilise `$HOME` si aucun dossier n'est précisé).
  - `quit` (ou `exit`) : quitte proprement la boucle du shell.
  - `pwd` : affiche le répertoire de travail courant via `getcwd()`.
  - `say ...` (ou `echo ...`) : affiche ses arguments sur la sortie standard.
  - `help` : affiche l'aide des commandes, alias et opérateurs disponibles.
  - `history` : affiche l'historique des commandes de la session (jusqu'à 100 entrées).
  - `path` : affiche la valeur de la variable d'environnement `PATH`.
  - `osinfo` : affiche les informations du module (`Systèmes d'Exploitation -- UIR/ESIN`).
  - `info` : commande équivalente à `osinfo` affichant les informations du module.
  - `export [NOM=valeur]` : définit et exporte une variable d'environnement via `setenv()`, ou affiche toutes les variables d'environnement (`environ`) si aucun argument n'est fourni.
3. **Alias de commandes externes (`apply_alias`)** : traduits automatiquement avant l'appel à `execvp()` :
  - `list` -> `ls`
  - `show` -> `cat`
  - `copy` -> `cp`
  - `move` -> `mv`
  - `del` -> `rm`
  - `newdir` -> `mkdir`
  - `newfile` -> `touch`
4. **Pipes (`->`) et redirections (`<`, `>`, `>>`)** :
  - `execute_line` découpe la ligne sur l'opérateur `->` et relie les étapes via `pipe()` et `dup2()`, en fermant les descripteurs inutilisés dans le parent et les fils pour éviter tout blocage.
  - `apply_redirections` gère `<` (`O_RDONLY` vers `STDIN_FILENO`), `>` (`O_WRONLY | O_CREAT | O_TRUNC` vers `STDOUT_FILENO`) et `>>` (`O_WRONLY | O_CREAT | O_APPEND` vers `STDOUT_FILENO`) via `dup2()` (les opérateurs doivent être séparés par des espaces).
5. **Arrière-plan (`&`) et gestion de `SIGINT`** :
  - L'opérateur `&` en fin de commande lance le processus en arrière-plan sans bloquer le prompt, affiche `[<pid>] lance en arriere-plan` et enregistre le PID dans `$!`.
  - Le gestionnaire `handle_sigint` intercepte `SIGINT` (`Ctrl+C`) afin que le shell parent ne s'interrompe pas au prompt, tandis que `waitpid(-1, NULL, WNOHANG)` récolte les processus fils terminés en début de boucle pour éviter les zombies.
6. **Variables, substitutions, configuration et mode script (`run_script_file`)** :
  - Expansion de `$VAR`, `${VAR}`, `$?` (code de retour de la dernière commande) et `$!` (PID du dernier processus en arrière-plan) via `expand_variables`.
  - Substitution de commande via `$(commande)` et `` `commande` `` grâce à `command_substitute` (`popen`).
  - Chargement automatique de `~/.ocshrc` au démarrage du shell interactif (`load_startup_file`).
  - Exécution de fichiers scripts via `./ocsh script.ocsh` avec prise en charge des commentaires (`#`) et des structures de contrôle imbriquées `if ... then ... else ... fi`, `for VAR in ... do ... done` et `while ... do ... done` (`run_script_range`).

## 3. Compilation et exécution

### Prérequis
- Environnement Linux avec un compilateur C (`gcc`) et `make`.

### Compilation avec `Makefile` ou `gcc`

Placez-vous dans le dossier `code/` :

'''bash
cd code
make

Ou compilez directement avec `gcc` :

gcc -Wall -Wextra -std=c11 -D_POSIX_C_SOURCE=200809L -o ocsh ocsh.c

Pour nettoyer les fichiers compilés :

'''text
'''bash
make clean

### Lancement de `ocsh`

- **Mode interactif (REPL)** :
./ocsh

- **Mode script** :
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
ocsh> osinfo
ocsh> quit

## 5. Concepts du cours mobilisés

- **Programme vs processus** : un programme est juste un fichier sur le disque (comme l'exécutable `ocsh`), alors qu'un processus est ce programme en train de tourner en mémoire avec son propre PID, sa mémoire et ses fichiers ouverts.
- **Appels système `fork()` / `execvp()` / `waitpid()`** : `fork()` crée un clone (un processus fils) du shell, `execvp()` remplace le code de ce fils par la commande à lancer (ex. `ls`), et `waitpid()` fait attendre le shell parent jusqu'à ce que la commande soit finie tout en récupérant son code de retour.
- **Processus zombies et orphelins** : un processus zombie est un fils terminé dont le parent n'a pas encore lu le statut de fin (évité ici avec `waitpid(-1, NULL, WNOHANG)`), tandis qu'un orphelin est un fils dont le parent meurt en premier et qui est repris en charge par `systemd`/`init` (PID 1).
- **Builtins non forkables** : certaines commandes comme `go`/`cd`, `quit`/`exit` ou `export` doivent s'exécuter directement dans le shell parent et non dans un fils, sinon le changement de dossier, la sortie ou la variable d'environnement disparaîtraient à la fin du fils.
- **IPC et descripteurs de fichiers (`0`, `1`, `2`)** : chaque processus utilise `0` (entrée standard), `1` (sortie standard) et `2` (erreur standard) ; `pipe()` crée un canal entre deux commandes (`->`), et `dup2()` redirige ces entrées/sorties vers un fichier (`<`, `>`, `>>`) ou vers un pipe.
- **Signaux et frontière mode utilisateur / mode noyau** : un signal (comme `SIGINT` avec `Ctrl+C`) est un message envoyé à un processus pour l'interrompre ou le prévenir ; le mode utilisateur est l'espace normal de ton programme, et le mode noyau est l'espace privilégié où le système exécute les appels système (`fork`, `open`, `pipe`, etc.).
