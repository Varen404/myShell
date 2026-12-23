#include <cctype>
#include <cerrno>
#include <climits>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <iostream>
#include <string>
#include <sys/wait.h>
#include <unistd.h>
#include <vector>

using namespace std;

const string GREEN("\033[0;32m");
const string RESET("\033[0m");

//Code de retour de la dernière commande (0 = succès), lu par $? et &&
int lastStatus = 0;

//Mis à 1 quand l'utilisateur fait Ctrl+C
volatile sig_atomic_t interrupted = 0;

//Un mot garde ses guillemets : ils sont traités au moment de l'exécution
struct Token {
    enum Type { WORD, PIPE, AND, REDIR_IN, REDIR_OUT, REDIR_APPEND };
    Type type;
    string text;
};

struct Redirection {
    Token::Type type;
    string file;
};

//Une commande simple, ex : grep "test" < in.txt > out.txt
struct Command {
    vector<string> words;
    vector<Redirection> redirections;
};

//Des commandes reliées par |
using Pipeline = vector<Command>;

/* ---------- 1. Découpage de la ligne en morceaux ---------- */

bool tokenize(const string& line, vector<Token>& tokens)
{
    size_t i = 0;

    while(i < line.size()){
        char c = line[i];

        if(isspace(static_cast<unsigned char>(c))){
            i++;
        }
        else if(line.compare(i, 2, "&&") == 0){
            tokens.push_back({Token::AND, "&&"});
            i += 2;
        }
        else if(line.compare(i, 2, "||") == 0 || c == '&' || c == ';'){
            cerr << "shell: operator not supported: " << (c == '|' ? "||" : string(1, c)) << endl;
            return false;
        }
        else if(c == '|'){
            tokens.push_back({Token::PIPE, "|"});
            i++;
        }
        else if(line.compare(i, 2, ">>") == 0){
            tokens.push_back({Token::REDIR_APPEND, ">>"});
            i += 2;
        }
        else if(c == '>'){
            tokens.push_back({Token::REDIR_OUT, ">"});
            i++;
        }
        else if(c == '<'){
            tokens.push_back({Token::REDIR_IN, "<"});
            i++;
        }
        else {
            //Un mot continue jusqu'à un espace ou un opérateur hors guillemets
            string word;
            char quote = 0;

            while(i < line.size()){
                c = line[i];

                if(quote == 0 && (isspace(static_cast<unsigned char>(c)) || strchr("|&;<>", c))){
                    break;
                }
                if(c == '\\' && quote != '\''){
                    if(i + 1 == line.size()){
                        cerr << "shell: nothing after \\" << endl;
                        return false;
                    }
                    word += c;
                    word += line[i + 1];
                    i += 2;
                    continue;
                }
                if(quote == 0 && (c == '"' || c == '\'')){
                    quote = c;
                }
                else if(c == quote){
                    quote = 0;
                }
                word += c;
                i++;
            }

            if(quote != 0){
                cerr << "shell: missing closing " << quote << endl;
                return false;
            }
            tokens.push_back({Token::WORD, word});
        }
    }
    return true;
}

/* ---------- 2. Construction des pipelines ---------- */

//Une ligne = des pipelines séparés par &&
bool parse(const vector<Token>& tokens, vector<Pipeline>& pipelines)
{
    pipelines.assign(1, Pipeline(1));

    for(size_t i = 0; i < tokens.size(); i++){
        const Token& token = tokens[i];
        Command& current = pipelines.back().back();

        if(token.type == Token::WORD){
            current.words.push_back(token.text);
        }
        else if(token.type == Token::PIPE || token.type == Token::AND){
            if(current.words.empty()){
                cerr << "shell: syntax error near " << token.text << endl;
                return false;
            }
            if(token.type == Token::PIPE){
                pipelines.back().emplace_back();
            }
            else {
                pipelines.emplace_back(1);
            }
        }
        else {
            //Une redirection doit être suivie d'un nom de fichier
            if(i + 1 == tokens.size() || tokens[i + 1].type != Token::WORD){
                cerr << "shell: file name expected after " << token.text << endl;
                return false;
            }
            current.redirections.push_back({token.type, tokens[i + 1].text});
            i++;
        }
    }

    if(pipelines.back().back().words.empty()){
        cerr << "shell: incomplete command" << endl;
        return false;
    }
    return true;
}

/* ---------- 3. Guillemets, variables et ~ ---------- */

//Lit la variable placée à word[i] == '$' et avance i juste après
string readVariable(const string& word, size_t& i)
{
    i++;

    if(i < word.size() && word[i] == '?'){
        i++;
        return to_string(lastStatus);
    }

    size_t start = i;
    size_t end;
    bool braces = i < word.size() && word[i] == '{';

    if(braces){
        start++;
        end = word.find('}', start);
        if(end == string::npos){
            return "$";
        }
        i = end + 1;
    }
    else {
        end = start;
        while(end < word.size() && (isalnum(static_cast<unsigned char>(word[end])) || word[end] == '_')){
            end++;
        }
        i = end;
        if(end == start){
            return "$";
        }
    }

    const char* value = getenv(word.substr(start, end - start).c_str());
    return value != nullptr ? value : "";
}

string expandWord(const string& word)
{
    string result;
    char quote = 0;
    size_t i = 0;

    //~ et ~/dossier deviennent le dossier personnel
    if(word == "~" || word.compare(0, 2, "~/") == 0){
        const char* home = getenv("HOME");
        result = home != nullptr ? home : "~";
        i = 1;
    }

    while(i < word.size()){
        char c = word[i];

        if(c == '\\' && quote != '\''){
            //Entre "", \ ne protège que " \ et $
            char next = word[i + 1];
            if(quote == '"' && next != '"' && next != '\\' && next != '$'){
                result += c;
            }
            result += next;
            i += 2;
        }
        else if(quote == 0 && (c == '"' || c == '\'')){
            quote = c;
            i++;
        }
        else if(quote != 0 && c == quote){
            quote = 0;
            i++;
        }
        else if(c == '$' && quote != '\''){
            result += readVariable(word, i);
        }
        else {
            result += c;
            i++;
        }
    }
    return result;
}

vector<string> expandWords(const vector<string>& words)
{
    vector<string> args;

    for(const string& word : words){
        string value = expandWord(word);

        //Une variable vide disparaît, mais "" reste un argument vide
        if(!value.empty() || word.find_first_of("\"'") != string::npos){
            args.push_back(value);
        }
    }
    return args;
}

/* ---------- 4. Commandes intégrées ---------- */

int cdir(const vector<string>& args)
{
    if(args.size() > 2){
        cerr << "cd: too many arguments" << endl;
        return 1;
    }

    string target;

    if(args.size() == 2){
        target = args[1];
    }
    else {
        const char* home = getenv("HOME");
        if(home == nullptr){
            cerr << "cd: HOME variable not found" << endl;
            return 1;
        }
        target = home;
    }

    if(chdir(target.c_str()) != 0){
        cerr << "cd: " << target << ": " << strerror(errno) << endl;
        return 1;
    }

    char cwd[PATH_MAX];
    if(getcwd(cwd, sizeof(cwd)) != nullptr){
        setenv("PWD", cwd, 1);
    }
    return 0;
}

void printHelp()
{
    cout << "Built-in commands:" << endl;
    cout << "  cd [dir]     - Change directory (home by default)" << endl;
    cout << "  exit [code]  - Exit the shell" << endl;
    cout << "  help         - Show this help" << endl;
    cout << "  tell         - Get a message from Shell" << endl;
    cout << "Operators:" << endl;
    cout << "  a | b        - Send the output of a to b" << endl;
    cout << "  a && b       - Run b only if a succeeds" << endl;
    cout << "  < > >>       - Read from, write to, append to a file" << endl;
    cout << "Everything else (ls, nano, ps...) runs as an external program." << endl;
}

bool isBuiltin(const string& name)
{
    return name == "cd" || name == "exit" || name == "help"
        || name == "tell" || name == "Hello" || name == "Hi";
}

int runBuiltin(const vector<string>& args)
{
    if(args[0] == "cd"){
        return cdir(args);
    }
    if(args[0] == "exit"){
        int code = lastStatus;

        if(args.size() > 1){
            char* end = nullptr;
            code = static_cast<int>(strtol(args[1].c_str(), &end, 10));
            if(args[1].empty() || *end != '\0'){
                cerr << "exit: number expected" << endl;
                return 2;
            }
        }
        cout.flush();
        //_exit : dans un pipe, on est dans une copie du shell
        _exit(code & 255);
    }
    if(args[0] == "help"){
        printHelp();
    }
    else if(args[0] == "tell"){
        cout << "I'm a shell, hope you weren't expecting anything else" << endl;
    }
    else {
        cout << "Hi ! For any help, type help !" << endl;
    }
    return 0;
}

/* ---------- 5. Exécution ---------- */

bool applyRedirections(const vector<Redirection>& redirections)
{
    for(const Redirection& redirection : redirections){
        string file = expandWord(redirection.file);
        int flags = O_RDONLY;
        int target = STDIN_FILENO;

        if(redirection.type != Token::REDIR_IN){
            flags = O_WRONLY | O_CREAT;
            flags |= redirection.type == Token::REDIR_APPEND ? O_APPEND : O_TRUNC;
            target = STDOUT_FILENO;
        }

        int fd = open(file.c_str(), flags, 0644);
        if(fd < 0){
            cerr << "shell: " << file << ": " << strerror(errno) << endl;
            return false;
        }
        if(fd != target){
            dup2(fd, target);
            close(fd);
        }
    }
    return true;
}

//cd et exit doivent agir sur le shell lui-même : pas de fork ici
int runBuiltinInShell(const Command& command, const vector<string>& args)
{
    int savedIn = fcntl(STDIN_FILENO, F_DUPFD_CLOEXEC, 10);
    int savedOut = fcntl(STDOUT_FILENO, F_DUPFD_CLOEXEC, 10);

    int status = applyRedirections(command.redirections) ? runBuiltin(args) : 1;
    cout.flush();

    dup2(savedIn, STDIN_FILENO);
    dup2(savedOut, STDOUT_FILENO);
    close(savedIn);
    close(savedOut);
    return status;
}

//Exécuté dans le processus enfant : ne revient jamais
[[noreturn]] void runChild(const Command& command)
{
    //L'enfant reprend le comportement normal de Ctrl+C et Ctrl+\ .
    signal(SIGINT, SIG_DFL);
    signal(SIGQUIT, SIG_DFL);

    if(!applyRedirections(command.redirections)){
        _exit(1);
    }

    vector<string> args = expandWords(command.words);
    if(args.empty()){
        _exit(0);
    }
    if(isBuiltin(args[0])){
        int status = runBuiltin(args);
        cout.flush();
        _exit(status);
    }

    //execvp attend un tableau de char* terminé par nullptr
    vector<char*> cArgs;
    for(string& arg : args){
        cArgs.push_back(&arg[0]);
    }
    cArgs.push_back(nullptr);

    execvp(cArgs[0], cArgs.data());

    //On n'arrive ici que si execvp a échoué
    if(errno == ENOENT){
        cerr << "shell: " << args[0] << ": command not found" << endl;
        _exit(127);
    }
    cerr << "shell: " << args[0] << ": " << strerror(errno) << endl;
    _exit(126);
}

int waitChild(pid_t pid)
{
    int status = 0;

    while(waitpid(pid, &status, 0) < 0){
        if(errno != EINTR){
            perror("waitpid failed");
            return 1;
        }
    }
    if(WIFSIGNALED(status)){
        return 128 + WTERMSIG(status);
    }
    return WEXITSTATUS(status);
}

int runPipeline(const Pipeline& pipeline)
{
    if(pipeline.size() == 1){
        vector<string> args = expandWords(pipeline[0].words);
        if(!args.empty() && isBuiltin(args[0])){
            return runBuiltinInShell(pipeline[0], args);
        }
    }

    vector<pid_t> children;
    int previousRead = -1; //Sortie du pipe précédent
    bool failed = false;

    for(size_t i = 0; i < pipeline.size(); i++){
        bool last = i + 1 == pipeline.size();
        int fds[2] = {-1, -1};

        //O_CLOEXEC : les pipes se ferment tout seuls au moment de execvp
        if(!last && pipe2(fds, O_CLOEXEC) != 0){
            perror("pipe failed");
            failed = true;
            break;
        }

        cout.flush();
        pid_t pid = fork();

        if(pid == 0){
            if(previousRead != -1){
                dup2(previousRead, STDIN_FILENO);
                close(previousRead);
            }
            if(!last){
                dup2(fds[1], STDOUT_FILENO);
                close(fds[0]);
                close(fds[1]);
            }
            runChild(pipeline[i]);
        }

        //Le parent ferme ses copies, sinon le lecteur attendrait sans fin
        if(previousRead != -1){
            close(previousRead);
        }
        if(!last){
            close(fds[1]);
        }
        previousRead = fds[0];

        if(pid < 0){
            perror("fork failed");
            failed = true;
            break;
        }
        children.push_back(pid);
    }

    if(failed && previousRead != -1){
        close(previousRead);
    }

    //Le résultat d'un pipeline est celui de sa dernière commande
    int status = 0;
    for(pid_t pid : children){
        status = waitChild(pid);
    }
    return failed ? 1 : status;
}

void runLine(const string& line)
{
    vector<Token> tokens;
    vector<Pipeline> pipelines;

    if(!tokenize(line, tokens)){
        lastStatus = 2;
        return;
    }
    if(tokens.empty()){
        return;
    }
    if(!parse(tokens, pipelines)){
        lastStatus = 2;
        return;
    }

    for(const Pipeline& pipeline : pipelines){
        lastStatus = runPipeline(pipeline);
        if(lastStatus != 0){
            break;
        }
    }
}

/* ---------- 6. Boucle principale ---------- */

void onInterrupt(int)
{
    interrupted = 1;
}

//Affiche le chemin du dossier en vert
void printPrompt()
{
    char cwd[PATH_MAX];

    if(getcwd(cwd, sizeof(cwd)) != nullptr){
        cout << GREEN << cwd << " " << RESET;
    }
    cout << "Shell> " << flush;
}

int main()
{
    //Sans SA_RESTART, Ctrl+C interrompt la lecture et réaffiche l'invite
    struct sigaction action = {};
    action.sa_handler = onInterrupt;
    sigaction(SIGINT, &action, nullptr);
    signal(SIGQUIT, SIG_IGN);

    //Pas d'invite si les commandes viennent d'un fichier ou d'un pipe
    bool interactive = isatty(STDIN_FILENO);

    if(interactive){
        cout << "Shell" << endl;
        cout << "Type 'exit' to quit, 'help' for info" << endl;
        cout << "------------------------------------" << endl;
    }

    string line;

    while(true){
        interrupted = 0;
        if(interactive){
            printPrompt();
        }

        if(!getline(cin, line)){
            if(interrupted){
                cin.clear();
                clearerr(stdin);
                cout << endl;
                continue;
            }
            //Ctrl+D ou fin du fichier
            if(interactive){
                cout << endl;
            }
            break;
        }

        interrupted = 0;
        runLine(line);

        //Ctrl+C pendant une commande : on repart sur une ligne propre
        if(interactive && interrupted){
            cout << endl;
        }
    }
    return lastStatus;
}
