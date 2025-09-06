#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <signal.h>
#include <unistd.h>
#include <ctype.h>
#include <readline/readline.h>
#include <readline/history.h>
#include "env_table.h"
#include "env_builtin.h"


extern t_env_table g_env;
int g_exit_status = 0;

/* ===== ユーティリティ ===== */
static int is_blank_line(const char *s) {
    const unsigned char *p = (const unsigned char *)s;
    for (; *p; ++p)
    {
        if (!isspace(*p))
            return 0;
    }
    return 1;
}

/* 連結: dst + mid + src を新しいバッファで返す（dstはfree）*/
static char *join3_take_left(char *dst, const char *mid, const char *src) {
    size_t a = dst ? strlen(dst) : 0;
    size_t b = mid ? strlen(mid) : 0;
    size_t c = src ? strlen(src) : 0;
    char *out = malloc(a + b + c + 1);
    if (!out) 
    {
        free(dst);
        return NULL; 
    }
    if (a) 
        memcpy(out, dst, a);
    if (b) 
        memcpy(out + a, mid, b);
    if (c) 
        memcpy(out + a + b, src, c);
    out[a + b + c] = '\0';
    free(dst);
    return out;
}

/* ===== 続きが必要かを判定 ===== */
typedef enum e_more {
    MORE_NONE = 0,
    MORE_QUOTE_S,   // '
    MORE_QUOTE_D,   // "
    MORE_OP         // 行末が | / < / >
} t_more;

static t_more need_more_input(const char *s) {
    int q = 0; // 0, '\'' or '"'
    for (size_t i = 0; s[i]; ++i) {
        char c = s[i];
        if (q == 0) {
            if (c == '\'' || c == '"') 
                q = c;
            else if (c == '\\' && s[i+1]) 
                i++; // 簡易エスケープ飛ばし
        } else if (q == '\'') {
            if (c == '\'') 
                q = 0;
        } else { // q == '"'
            if (c == '"' && (i == 0 || s[i-1] != '\\')) 
                q = 0; // \" は閉じない
        }
    }
    if (q == '\'') 
        return MORE_QUOTE_S;
    if (q == '"')  
        return MORE_QUOTE_D;

    const char *p = s + strlen(s);
    while (p > s && isspace((unsigned char)p[-1])) 
        --p;
    if (p == s) 
        return MORE_NONE;
    char last = p[-1];
    if (last == '|' || last == '<' || last == '>') 
        return MORE_OP;
    return MORE_NONE;
}

/* ===== REPLモード（薄い下準備） ===== */
static int g_interactive = -1;

static void init_repl_mode(void) {
    if (g_interactive == -1)
        g_interactive = isatty(STDIN_FILENO);
}
static char *read_line_repl(const char *prompt) {
    char *line = readline(prompt);
    if (line && *line && !is_blank_line(line)) 
        add_history(line); // 空白だけは履歴に入れない
    return line;
}
/* PS2 用：履歴には入れない */
static char *read_line_ps2(const char *prompt) {
    return readline(prompt);
}
static void say_goodbye(int status) {
    if (g_interactive)
        printf("Bye! (status=%d)\n", status);
}

/* ===== SIGINTはフラグだけ立てる ===== */
static volatile sig_atomic_t g_sigint_flag = 0;

static void sigint_handler(int signo) {
    (void)signo;
    g_sigint_flag = 1;          // 非同期シグナル安全
}

/* ===== Readline側でフラグを消費する（安全地帯） ===== */
static int on_readline_event(void) {
    if (g_sigint_flag) {
        g_sigint_flag = 0;
        g_exit_status = 130;

        write(STDOUT_FILENO, "\n", 1);  // 見た目を整える
        rl_replace_line("", 0);
        rl_on_new_line();
        rl_redisplay();
    }
    return 0;
}

/* ===== シグナル設定 ===== */
static void install_signal_handlers(void)
{
    struct sigaction sa;

    rl_catch_signals = 0;           // GNU Readlineのデフォルト処理は無効化

    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = sigint_handler;
    sigemptyset(&sa.sa_mask);
    sa.sa_flags = SA_RESTART;       // read()再開
    sigaction(SIGINT, &sa, NULL);

    sa.sa_handler = SIG_IGN;        // Ctrl-\ は無視
    sigaction(SIGQUIT, &sa, NULL);

    rl_event_hook = on_readline_event;  // 続き処理で ^C を綺麗に扱う
}

/* ===== 続き読み: 行末演算子 / 未閉クォートに対応 ===== */
static char *read_full_command_line(char *first_line) {
    char *acc = first_line;
    for (;;) {
        t_more need = need_more_input(acc);
        if (need == MORE_NONE) return acc;   // 完成

        // 続きのプロンプト
        const char *ps2 =
            (need == MORE_OP)      ? "> " :
            (need == MORE_QUOTE_S) ? "quote> " :
                                    "dquote> ";

        char *next = read_line_ps2(ps2);
        if (!next) {
            // EOF（Ctrl-D）で未完成 → bash と同様に syntax error
            if (need == MORE_QUOTE_S)
                fprintf(stderr, "minishell: unexpected EOF while looking for matching '\''\n");
            else if (need == MORE_QUOTE_D)
                fprintf(stderr, "minishell: unexpected EOF while looking for matching '\"'\n");
            else
                fprintf(stderr, "minishell: syntax error near unexpected token `newline'\n");
            g_exit_status = 258;
            free(acc);
            return NULL;
        }

        // PS2 で空行ならそのまま次を待つ（Ctrl-C ならフックで行は消えて次へ）
        // 連結（bashはクォート継続で改行が文字として入る挙動。簡易に常に '\n' を挟む）
        acc = join3_take_left(acc, "\n", next);
        free(next);
        if (!acc) {
            fprintf(stderr, "minishell: allocation error\n");
            g_exit_status = 1;
            return NULL;
        }
    }
}

/* ===== コマンド処理の枠組み ===== */
void process_command(const char *cmd)
{
    if (strcmp(cmd, "exit") == 0)
        { 
            say_goodbye(g_exit_status); 
            _exit(0); 
        }
    if (strcmp(cmd, "env") == 0) 
        { 
            bi_env(); 
            g_exit_status = 0; 
            return; 
        }
    if (!strncmp(cmd, "export ", 7)) 
        { 
            g_exit_status = bi_export_one(cmd+7);
            return; 
        }
    if (!strncmp(cmd, "unset ", 6)) 
    { 
        g_exit_status = bi_unset_one(cmd+6);
        return; 
    }
    printf("処理しました: [%s]\n", cmd);
    g_exit_status = 0;
}

/* ===== main ===== */
int main(int argc, char **argv, char **envp)
{
    (void)argc;
    (void)argv;
    install_signal_handlers();
    init_repl_mode();

    if (env_table_init(&g_env, 128) == -1)
    { 
        fprintf(stderr, "minishell: env alloc error\n"); 
        return 1; 
    }
    if (env_table_load_envp(&g_env, envp) == -1)
    { 
        fprintf(stderr, "minishell: env load error\n"); 
        env_table_destroy(&g_env); 
        return 1; 
    }

    for (;;) {
        char *line = read_line_repl("myshell> ");
        if (!line) {                 // Ctrl-D / EOF
            say_goodbye(g_exit_status);
            break;
        }
        if (is_blank_line(line)) { free(line); continue; }

        // --- ここで「続きが必要なら」PS2で追加入力 ---
        char *full = read_full_command_line(line);  // lineは内部で使われ続ける
        if (!full) {              // エラー or ^D で未完成
            continue;             // ステータスは関数内で設定済み
        }

        process_command(full);
        free(full);
    }
    env_table_destroy(&g_env);
    return g_exit_status;
}
