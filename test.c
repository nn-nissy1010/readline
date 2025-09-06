#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <signal.h>
#include <unistd.h>
#include <ctype.h>
#include <readline/readline.h>
#include <readline/history.h>

/* ============ 診断ログのON/OFF ============ */
#ifndef MSHELL_DEBUG
#define MSHELL_DEBUG 0
#endif
#define DBG(fmt, ...) do{ if(MSHELL_DEBUG){ fprintf(stderr,"[dbg] " fmt "\n", ##__VA_ARGS__);} }while(0)

/* ============ GNU Readline 判定 ============ */
#if defined(RL_READLINE_VERSION) || defined(RL_VERSION_MAJOR)
  #define USING_GNU_READLINE 1
#else
  #define USING_GNU_READLINE 0
#endif

int g_exit_status = 0;

/* ====== 前処理ヘルパ（トークナイズ前チェック） ====== */
static int is_blank_line(const char *s) {
    const unsigned char *p = (const unsigned char *)s;
    for (; *p; ++p) if (!isspace(*p)) return 0;
    return 1;
}

// 簡易版：\'や\"のエスケープは未対応（学習用）
static int has_unclosed_quotes(const char *s) {
    char q = 0;
    for (; *s; ++s) {
        if (!q && (*s == '\'' || *s == '"')) q = *s;
        else if (q && *s == q) q = 0;
    }
    return q != 0;
}

// 行末（末尾空白除去後）が |, <, > で終わっていたらNG
static int ends_with_bad_operator(const char *s) {
    const char *p = s + strlen(s);
    while (p > s && isspace((unsigned char)p[-1])) --p;
    if (p == s) return 0; // 実質空
    char c = p[-1];
    return (c == '|' || c == '<' || c == '>');
}

/* ===== REPLモード（薄い下準備） ===== */
static int g_interactive = -1;
static void init_repl_mode(void) {
    if (g_interactive == -1)
        g_interactive = isatty(STDIN_FILENO);
    DBG("interactive=%d, lib=%s",
        g_interactive, USING_GNU_READLINE ? "GNU Readline" : "libedit/other");
}
static char *read_line_repl(const char *prompt) {
    char *line = readline(prompt);
    if (line && *line && !is_blank_line(line)) add_history(line);
    return line;
}
static void say_goodbye(int status) {
    if (g_interactive)
        printf("Bye! (status=%d)\n", status);
}

/* ===== SIGINTはフラグだけ立てる ===== */
static volatile sig_atomic_t g_sigint_flag = 0;

static void sigint_handler(int signo) {
    (void)signo;
    g_sigint_flag = 1;          // 非同期安全：フラグのみ
}

/* ===== Readline側フック ===== */
#if USING_GNU_READLINE
static int on_readline_event(void) {
    if (g_sigint_flag) {
        g_sigint_flag = 0;
        g_exit_status = 130;
        write(STDOUT_FILENO, "\n", 1);
        rl_replace_line("", 0);
        rl_on_new_line();
        rl_redisplay();
        DBG("SIGINT handled by rl_event_hook");
    }
    return 0;
}
#endif

/* ===== シグナル設定 ===== */
static void install_signal_handlers(void)
{
    struct sigaction sa;

#if USING_GNU_READLINE
    rl_catch_signals = 0;           // GNU Readlineのデフォルト処理は無効化
#endif

    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = sigint_handler;
    sigemptyset(&sa.sa_mask);
    sa.sa_flags = SA_RESTART;       // read()再開
    sigaction(SIGINT, &sa, NULL);

    sa.sa_handler = SIG_IGN;        // Ctrl-\ は無視
    sigaction(SIGQUIT, &sa, NULL);

#if USING_GNU_READLINE
    rl_event_hook = on_readline_event;
    DBG("rl_event_hook installed");
#else
    DBG("rl_event_hook not available (libedit?)");
#endif
}

/* ===== コマンド処理の枠組み ===== */
void process_command(const char *cmd)
{
    if (strcmp(cmd, "exit") == 0) {
        say_goodbye(g_exit_status);
        _exit(0);
    }
    printf("処理しました: [%s]\n", cmd);
    g_exit_status = 0;
}

/* ===== main ===== */
int main(void)
{
    install_signal_handlers();
    init_repl_mode();

    for (;;) {
        char *line = read_line_repl("myshell> ");
        if (!line) {                 // Ctrl-D / EOF
            say_goodbye(g_exit_status);
            break;
        }

        /* --- ここから前処理チェック --- */
        if (is_blank_line(line)) { free(line); continue; }

        if (has_unclosed_quotes(line)) {
            fprintf(stderr, "minishell: unclosed quote\n");
            g_exit_status = 258;
            free(line);
            continue;
        }

        if (ends_with_bad_operator(line)) {
            fprintf(stderr, "minishell: syntax error near unexpected token `newline'\n");
            g_exit_status = 258;
            free(line);
            continue;
        }
        /* --- ここまで --- */

        process_command(line);
        free(line);

#if !USING_GNU_READLINE
        /* libedit/その他のときは、readline待ち中にフックが動かない場合がある。
           その場合の最低限フォールバック：ループの各周回でSIGINTフラグを消費 */
        if (g_sigint_flag) {
            g_sigint_flag = 0;
            g_exit_status = 130;
            write(STDOUT_FILENO, "\n", 1);
            /* 次の readline 呼び出しでプロンプトが綺麗に出る */
            DBG("SIGINT handled in main-loop fallback");
        }
#endif
    }
    return g_exit_status;
}
