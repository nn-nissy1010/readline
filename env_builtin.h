#ifndef ENV_BUILTIN_H
#define ENV_BUILTIN_H

#include "env_table.h"


// ここにビルトインのプロトタイプを置く → 他ファイルから参照可能
extern t_env_table g_env; // 実体は env_builtin.c で定義
int bi_env(void);
int bi_export_one(const char *arg);
int bi_unset_one(const char *arg);


#endif
