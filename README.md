# myShell

Un petit shell écrit en C++ pour Linux. Il lit une commande, la découpe, puis l'exécute avec `fork` et `execvp`.

## Fonctionnalités

- Lancer des programmes : `ls -l`, `grep main shell.cpp`
- Pipes : `ls | grep cpp`
- Enchaîner avec `&&` : `make && ./shell`
- Redirections : `<`, `>` et `>>`
- Guillemets `"..."` et `'...'`, variables `$HOME`, `$?`, et `~`
- Commandes intégrées : `cd`, `exit`, `help`
- `Ctrl+C` arrête la commande en cours, pas le shell

## Prérequis

- Linux (ou WSL)
- `g++` (C++17) et `make`

Sur Debian / Ubuntu :

```bash
sudo apt install g++ make
```

## Compilation

```bash
make
```

Cela crée l'exécutable `shell`.

## Utilisation

```bash
./shell
```

ou directement `make run`. Pour quitter : `exit` ou `Ctrl+D`.

## Tests

```bash
make test
```

Le script `tests.sh` envoie des commandes au shell et compare le résultat à ce qui est attendu.

## Nettoyage

```bash
make clean
```

Supprime l'exécutable `shell`.
