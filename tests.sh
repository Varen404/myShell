#!/usr/bin/env bash
# Compare la sortie du shell au résultat attendu. Lancer avec : make test

SHELL_BIN="$(cd "$(dirname "$0")" && pwd)/shell"
TMP="$(mktemp -d)"
trap 'rm -rf "$TMP"' EXIT
cd "$TMP" || exit 1

ok=0
ko=0

# check "nom" "commandes" "sortie attendue"
check() {
    local result
    result="$(printf '%s\n' "$2" | HOME="$TMP" timeout 5 "$SHELL_BIN" 2>&1)"
    if [ "$result" = "$3" ]; then
        ok=$((ok + 1))
        echo "OK  $1"
    else
        ko=$((ko + 1))
        echo "KO  $1"
        echo "    attendu : $3"
        echo "    obtenu  : $result"
    fi
}

check "commande simple"        'echo salut'                         'salut'
check "guillemets doubles"     'echo "bonjour   toi"'               'bonjour   toi'
check "guillemets simples"     "echo '\$HOME | x'"                  '$HOME | x'
check "guillemet echappe"      'echo "a \" b" c\ d'                 'a " b c d'
check "argument vide"          'printf "[%s]" "" a'                 '[][a]'
check "guillemet non ferme"    'echo "oups'                         'shell: missing closing "'
check "variable"               'echo $HOME "${HOME}/x"'             "$TMP $TMP/x"
check "variable vide"          'echo a $INCONNUE b'                 'a b'
check "tilde"                  'cd / && cd ~ && pwd'                "$TMP"
check "PWD suit cd"            'cd / && echo $PWD'                  '/'
check "code de retour"         $'false\necho $?'                    '1'
check "commande inconnue"      $'nexistepas\necho $?'               $'shell: nexistepas: command not found\n127'
check "ecriture >"             $'echo un > f\necho deux > f\ncat f' 'deux'
check "ajout >>"               $'echo trois >> f\ncat f'            $'deux\ntrois'
check "lecture <"              'wc -l < f'                          '2'
check "sans espaces"           'echo x>g&&cat<g|tr x y'             'y'
check "commande integree >"    $'tell > h\nwc -l < h'               '1'
check "fichier absent"         'cat < absent'                       'shell: absent: No such file or directory'
check "pipe"                   'printf "b\na\n" | sort | head -n 1' 'a'
check "pipe volumineux"        'seq 200000 | wc -l'                 '200000'
check "pipe interrompu"        'yes | head -n 1'                    'y'
check "&& succes"              'true && echo oui'                   'oui'
check "&& echec"               'false && echo non'                  ''
check "erreur de syntaxe"      'ls |'                               'shell: incomplete command'
check "operateur non gere"     'sleep 1 &'                          'shell: operator not supported: &'
check "ligne vide"             $'   \necho ok'                      'ok'
check "exit"                   $'exit \necho non'                   ''

printf 'exit 3\n' | "$SHELL_BIN"
if [ $? -eq 3 ]; then ok=$((ok + 1)); echo "OK  exit 3"; else ko=$((ko + 1)); echo "KO  exit 3"; fi

echo
echo "$ok reussis, $ko echoues"
[ "$ko" -eq 0 ]
