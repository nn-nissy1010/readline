#ifndef ENV_TABLE_H
#define ENV_TABLE_H
#include <stddef.h>


// オープンアドレス法（linear probing）の簡易ハッシュテーブル。
// 42 の制約を意識し、依存は標準 C/Posix のみ。


typedef struct s_env_pair {
char *key; // strdup したキー
char *val; // strdup した値（NULL もあり得る）
int tomb; // tombstone: 削除スロット（再ハッシュ時に使用）
} t_env_pair;


typedef struct s_env_table {
size_t cap; // スロット数（常に 2^n を推奨）
size_t size; // 実要素数（tombstone を除く）
t_env_pair *a; // 配列
} t_env_table;


// 作成/破棄
int env_table_init(t_env_table *t, size_t cap_hint);
void env_table_destroy(t_env_table *t);


// 基本操作
// 返り値: 0=OK, -1=alloc error
int env_table_set(t_env_table *t, const char *key, const char *val);
// 見つからなければ NULL
const char *env_table_get(const t_env_table *t, const char *key);
// 返り値: 1=削除した, 0=見つからず
int env_table_unset(t_env_table *t, const char *key);


// envp から取り込み / envp へ書き戻し（exec 用）
int env_table_load_envp(t_env_table *t, char **envp);
// 呼び出し側が free すること
char **env_table_to_envp(const t_env_table *t);


// デバッグ/列挙（必要なら）
typedef void (*t_env_iter_cb)(const char *k, const char *v, void *ud);
void env_table_foreach(const t_env_table *t, t_env_iter_cb cb, void *ud);


#endif
