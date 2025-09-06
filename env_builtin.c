#include <stdio.h>
#include "env_table.h"
#include <string.h>
#include <stdlib.h>

t_env_table g_env;


// 環境変数を "KEY=VAL" 形式で出力するコールバック
static void print_cb(const char *k, const char *v, void *ud) {
    (void)ud;  // 未使用引数

    if (v) {
        printf("%s=%s\n", k, v);
    } else {
        printf("%s=\n", k);
    }
}

// "env" コマンド相当
int bi_env(void) {
    env_table_foreach(&g_env, print_cb, NULL);
    return 0;
}

// "export KEY=VAL" の簡易版 (属性未対応)
int bi_export_one(const char *arg) {
    const char *eq = strchr(arg, '=');

    // "KEY" のみ（= が無い）場合は空文字をセット
    if (!eq) {
        return (env_table_set(&g_env, arg, "") == -1) ? 1 : 0;
    }

    // KEY と VAL に分離
    size_t klen = (size_t)(eq - arg);
    char *k = (char *)malloc(klen + 1);
    if (!k) return 1;

    memcpy(k, arg, klen);
    k[klen] = '\0';

    const char *v = eq + 1;
    int rc = env_table_set(&g_env, k, v);

    free(k);
    return (rc == -1) ? 1 : 0;
}

// "unset KEY" の簡易版
int bi_unset_one(const char *arg) {
    return env_table_unset(&g_env, arg) ? 0 : 0;
}
